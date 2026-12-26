// EBYTE E22 LoRa 모듈 모델. 펌웨어가 쓰는 동작만 흉내 낸다.
//   - M1=1 M0=0 : 설정 모드. 9600bps 에서만 C0/C1/C2 레지스터 명령에 응답
//   - M1=0 M0=0 : 일반 모드. 3바이트 시간 이상 비면 거기서 패킷을 끊어 송신
//   - AUX       : UART 수신/무선 송신/모드 전환/UART 출력 중 LOW
// 전파(감쇠, 충돌, LBT)는 다루지 않는다.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.UART;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Wireless
{
    public class E22Module : IPeripheral, IGPIOReceiver
    {
        public E22Module(IMachine machine, TimedUsart uart)
        {
            this.machine = machine;
            this.uart = uart;
            AUX = new GPIO();
            uart.CharReceived += OnByteFromMcu;
            Reset();
        }

        public void Reset()
        {
            regs = new byte[] { 0x00, 0x00, 0x00, 0x62, 0x00, 0x17, 0x03, 0x00, 0x00 };
            rx.Clear();
            m0 = m1 = false;
            busyUntil = TimeInterval.Empty;
            AUX.Set(true);
        }

        public void OnGPIO(int number, bool value)
        {
            var before = Mode;
            if(number == 0) m0 = value; else m1 = value;
            if(Mode != before) { rx.Clear(); Busy(TimeInterval.FromMilliseconds(2)); }
        }

        // 시험용: Pi 쪽에서 보낸 프레임이 전파로 도착했다고 치고 MCU 로 넘긴다.
        public void ReceiveFromAir(string hex)
        {
            var data = Enumerable.Range(0, hex.Length / 2).Select(i => Convert.ToByte(hex.Substring(2 * i, 2), 16)).ToArray();
            if(Mode != 0 || !BaudOk) { this.Log(LogLevel.Warning, "air data dropped (mode {0})", Mode); return; }
            Busy(TimeInterval.FromMicroseconds((ulong)(data.Length * 10000000L / uart.BaudRate)));
            foreach(var b in data) uart.WriteChar(b);
        }

        // 시험용: "ALERT:..." 명령을 v1.1 프레임(타입 0x02)으로 싸서 전파로 보낸다.
        public void ReceiveAlert(string line, uint seq) => ReceiveFromAir(Frame(0x02, seq, line));

        // 여러 명령을 빈틈없이 이어서 보낸다("A|B").
        public void ReceiveAlerts(string lines, uint seq) =>
            ReceiveFromAir(string.Concat(lines.Split('|').Select((l, i) => Frame(0x02, seq + (uint)i, l))));

        public static string Frame(byte type, uint seq, string payload)
        {
            var p = Encoding.ASCII.GetBytes(payload);
            var f = new List<byte> { 0xAA, 0x55, 0x02, type, (byte)(seq >> 24), (byte)(seq >> 16), (byte)(seq >> 8), (byte)seq, (byte)(p.Length >> 8), (byte)p.Length };
            f.AddRange(p);
            var crc = Crc(f.Skip(2));
            f.Add((byte)(crc >> 8)); f.Add((byte)crc);
            return string.Concat(f.Select(b => b.ToString("X2")));
        }

        public GPIO AUX { get; }
        public int Mode => (m0 ? 1 : 0) | (m1 ? 2 : 0);
        public uint SentPackets { get; private set; }
        public uint BadPackets { get; private set; }      // 잘렸거나 CRC 가 틀린 프레임
        public string LastPayload { get; private set; } = "";
        public int CountSent(string text) => sent.Count(p => p.Contains(text));
        public string Registers => string.Join(" ", regs.Select(b => b.ToString("X2")));

        private bool BaudOk => Mode == 2 ? Near(9600) : Near(new uint[] { 1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200 }[regs[3] >> 5]);
        private bool Near(uint rate) => Math.Abs((double)uart.BaudRate - rate) < rate * 0.03;

        private void OnByteFromMcu(byte b)
        {
            if(!BaudOk) return;
            rx.Add(b);
            var stamp = ++rxStamp;
            var gap = TimeInterval.FromMicroseconds((ulong)(3 * 10000000L / uart.BaudRate));
            if(Mode == 0) AUX.Set(false);
            machine.ScheduleAction(gap, _ =>
            {
                if(stamp != rxStamp || rx.Count == 0) return;
                var data = rx.ToArray();
                rx.Clear();
                if(Mode == 2) Command(data); else if(Mode == 0) Transmit(data);
            });
        }

        private void Command(byte[] c)
        {
            if(c.Length < 3) return;
            int start = c[1], len = c[2];
            var ok = start + len <= regs.Length && (c[0] == 0xC1 || ((c[0] == 0xC0 || c[0] == 0xC2) && c.Length == 3 + len));
            if(!ok) { foreach(var b in new byte[] { 0xFF, 0xFF, 0xFF }) uart.WriteChar(b); return; }
            if(c[0] != 0xC1) Array.Copy(c, 3, regs, start, len);
            uart.WriteChar(0xC1); uart.WriteChar(c[1]); uart.WriteChar(c[2]);
            for(var i = 0; i < len; i++) uart.WriteChar(start + i >= 7 ? (byte)0 : regs[start + i]);
        }

        private void Transmit(byte[] data)
        {
            var bps = new double[] { 300, 1200, 2400, 4800, 9600, 19200, 38400, 62500 }[regs[3] & 7];
            Busy(TimeInterval.FromMicroseconds((ulong)(data.Length * 8 / bps * 1e6) + 8000));
            var f = (regs[6] & 0x40) != 0 ? data.Skip(3).ToArray() : data;   // 고정점 헤더 3바이트
            SentPackets++;
            var good = f.Length >= 12 && f[0] == 0xAA && f[1] == 0x55 && f[2] == 0x02 && f.Length == 12 + (f[8] << 8 | f[9])
                && Crc(f.Skip(2).Take(f.Length - 4)) == (ushort)(f[f.Length - 2] << 8 | f[f.Length - 1]);
            if(good)
            {
                LastPayload = Encoding.ASCII.GetString(f, 10, f.Length - 12);
                sent.Add(LastPayload);
                this.Log(LogLevel.Info, "AIR TX type={0} seq={1} {2}", f[3], (uint)(f[4] << 24 | f[5] << 16 | f[6] << 8 | f[7]), LastPayload);
            }
            else
            {
                BadPackets++;
                this.Log(LogLevel.Warning, "AIR TX BROKEN {0} B: {1}", data.Length, string.Concat(data.Select(b => b.ToString("X2"))));
            }
        }

        private void Busy(TimeInterval time)
        {
            var until = machine.ElapsedVirtualTime.TimeElapsed + time;
            if(until > busyUntil) busyUntil = until;
            AUX.Set(false);
            machine.ScheduleAction(time, _ =>
            {
                if(machine.ElapsedVirtualTime.TimeElapsed >= busyUntil && rx.Count == 0) AUX.Set(true);
            });
        }

        private static ushort Crc(IEnumerable<byte> data)
        {
            ushort crc = 0xFFFF;
            foreach(var b in data)
            {
                crc ^= (ushort)(b << 8);
                for(var i = 0; i < 8; i++) crc = (ushort)((crc & 0x8000) != 0 ? (crc << 1) ^ 0x1021 : crc << 1);
            }
            return crc;
        }

        private readonly IMachine machine;
        private readonly TimedUsart uart;
        private readonly List<byte> rx = new List<byte>();
        private readonly List<string> sent = new List<string>();
        private byte[] regs;
        private bool m0, m1;
        private int rxStamp;
        private TimeInterval busyUntil;
    }
}
