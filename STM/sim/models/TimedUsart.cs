// STM32F4 USART 모델. Renode 기본 모델은 송신이 0초에 끝나고 오버런이 없다고
// 가정하므로, 타이밍 문제를 보려면 아래 세 가지가 필요하다.
//   - 송신: DR -> 시프트 레지스터 2단, 바이트마다 10비트 시간, TXE/TC 분리
//   - 수신: 선로에서 10비트 시간마다 1바이트, 수신 버퍼는 1바이트
//   - 오버런: RXNE 가 안 비워진 채 다음 바이트가 끝나면 새 바이트를 잃고 ORE=1
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.UART
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class TimedUsart : IDoubleWordPeripheral, IUART, IKnownSize
    {
        public TimedUsart(IMachine machine, uint frequency)
        {
            this.machine = machine;
            this.frequency = frequency;
            IRQ = new GPIO();
            Reset();
        }

        public void Reset()
        {
            generation++;
            brr = cr1 = cr2 = cr3 = gtpr = 0;
            txe = tc = true;
            rxne = ore = oreSeen = shiftBusy = rxBusy = false;
            wire.Clear();
            IRQ.Unset();
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case 0x00:
                oreSeen = ore;
                return (ore ? 1u << 3 : 0) | (rxne ? 1u << 5 : 0) | (tc ? 1u << 6 : 0) | (txe ? 1u << 7 : 0);
            case 0x04:
                rxne = false;
                if(oreSeen) { ore = false; oreSeen = false; }
                Update();
                return rdr;
            case 0x08: return brr;
            case 0x0C: return cr1;
            case 0x10: return cr2;
            case 0x14: return cr3;
            case 0x18: return gtpr;
            default: return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case 0x00:
                if((value & (1u << 5)) == 0) rxne = false;
                if((value & (1u << 6)) == 0) tc = false;
                break;
            case 0x04:
                if((cr1 & (UE | TE)) != (UE | TE)) return;
                tc = false;
                if(!shiftBusy) { StartShift((byte)value); }
                else
                {
                    if(!txe) LostTxBytes++;      // TXE 를 안 보고 쓴 경우
                    tdr = (byte)value;
                    txe = false;
                }
                break;
            case 0x08: brr = value & 0xFFFF; break;
            case 0x0C: cr1 = value & 0xBFFF; break;
            case 0x10: cr2 = value; break;
            case 0x14: cr3 = value; break;
            case 0x18: gtpr = value; break;
            }
            Update();
        }

        // 바깥(PC 또는 LoRa 모듈)에서 RX 선으로 들어오는 바이트
        public void WriteChar(byte value)
        {
            wire.Enqueue(value);
            if(!rxBusy) { rxBusy = true; ScheduleRx(); }
        }

        // 시험용: "A|B" 의 | 는 줄 끝(LF). 여러 줄을 빈틈없이 이어 보낸다.
        public void InjectLines(string text)
        {
            foreach(var c in text.Replace('|', '\n') + "\n") WriteChar((byte)c);
        }

        public GPIO IRQ { get; }
        public long Size => 0x400;
        public uint BaudRate => brr == 0 ? 0 : (frequency + brr / 2) / brr;
        public Bits StopBits => Bits.One;
        public Parity ParityBit => Parity.None;
        public uint OverrunCount { get; private set; }
        public uint LostTxBytes { get; private set; }
        public bool ReceiveInterruptEnabled => (cr1 & RXNEIE) != 0;
        public event Action<byte> CharReceived;

        private TimeInterval CharTime => TimeInterval.FromMicroseconds(BaudRate == 0 ? 87 : (ulong)(10000000.0 / BaudRate + 0.5));

        private void StartShift(byte b)
        {
            shiftBusy = true;
            var g = generation;
            machine.ScheduleAction(CharTime, _ =>
            {
                if(g != generation) return;
                CharReceived?.Invoke(b);
                if(!txe) { txe = true; StartShift(tdr); }
                else { shiftBusy = false; tc = true; }
                Update();
            });
        }

        private void ScheduleRx()
        {
            var g = generation;
            machine.ScheduleAction(CharTime, _ =>
            {
                if(g != generation) return;
                var b = wire.Dequeue();
                if((cr1 & (UE | RE)) == (UE | RE))
                {
                    if(rxne)
                    {
                        ore = true;
                        OverrunCount++;
                        this.Log(LogLevel.Info, "overrun: byte 0x{0:X2} lost", b);
                    }
                    else { rdr = b; rxne = true; }
                    Update();
                }
                if(wire.Count > 0) ScheduleRx(); else rxBusy = false;
            });
        }

        private void Update()
        {
            IRQ.Set(((cr1 & RXNEIE) != 0 && (rxne || ore)) || ((cr1 & TXEIE) != 0 && txe) || ((cr1 & TCIE) != 0 && tc));
        }

        private readonly IMachine machine;
        private readonly uint frequency;
        private readonly Queue<byte> wire = new Queue<byte>();
        private uint brr, cr1, cr2, cr3, gtpr;
        private byte rdr, tdr;
        private bool txe, tc, rxne, ore, oreSeen, shiftBusy, rxBusy;
        private int generation;

        private const uint UE = 1u << 13, TE = 1u << 3, RE = 1u << 2, RXNEIE = 1u << 5, TCIE = 1u << 6, TXEIE = 1u << 7;
    }
}
