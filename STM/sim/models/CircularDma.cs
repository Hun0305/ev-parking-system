// STM32F4 DMA2 모델(주변장치 -> 메모리만). Renode 기본 모델은 CIRC 비트를
// 기억하지 않아 HAL 이 한 번 받고 인터럽트를 꺼 버린다.
using System.Collections.Generic;
using System.Linq;
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.DMA
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class CircularDma : IDoubleWordPeripheral, IKnownSize, IGPIOReceiver, INumberedGPIOOutput
    {
        public CircularDma(IMachine machine)
        {
            this.machine = machine;
            Connections = Enumerable.Range(0, 8).ToDictionary(i => i, i => (IGPIO)new GPIO());
            Reset();
        }

        public void Reset()
        {
            regs = new uint[0x400 / 4];
            reload = new uint[8];
            foreach(var c in Connections.Values) c.Unset();
        }

        public uint ReadDoubleWord(long offset) => regs[offset / 4];

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset < 0x08) return;                                   // LISR/HISR 는 읽기 전용
            if(offset < 0x10) { regs[(offset - 8) / 4] &= ~value; }      // LIFCR/HIFCR
            else
            {
                if((offset - 0x10) % 0x18 == 0)                          // SxCR
                {
                    var s = (offset - 0x10) / 0x18;
                    if((value & 1) != 0 && (regs[offset / 4] & 1) == 0) reload[s] = regs[offset / 4 + 1];
                }
                regs[offset / 4] = value;
            }
            Update();
        }

        public void OnGPIO(int s, bool value)
        {
            var b = (0x10 + s * 0x18) / 4;
            if(!value || (regs[b] & 1) == 0 || regs[b + 1] == 0) return;
            var bus = machine.GetSystemBus(this);
            var size = 1u << (int)((regs[b] >> 11) & 3);
            var dst = regs[b + 3] + (((regs[b] >> 10) & 1) != 0 ? (reload[s] - regs[b + 1]) * size : 0);
            if(size == 2) bus.WriteWord(dst, (ushort)bus.ReadDoubleWord(regs[b + 2])); else bus.WriteDoubleWord(dst, bus.ReadDoubleWord(regs[b + 2]));
            regs[b + 1]--;
            if(regs[b + 1] == reload[s] / 2) Flag(s, 4);
            if(regs[b + 1] == 0)
            {
                Flag(s, 5);
                if((regs[b] & (1u << 8)) != 0) regs[b + 1] = reload[s]; else regs[b] &= ~1u;
            }
            Update();
        }

        public IReadOnlyDictionary<int, IGPIO> Connections { get; }
        public long Size => 0x400;

        private static int Shift(int s) => new[] { 0, 6, 16, 22 }[s % 4];
        private void Flag(int s, int bit) => regs[s / 4] |= 1u << (Shift(s) + bit);

        private void Update()
        {
            for(var s = 0; s < 8; s++)
            {
                var cr = regs[(0x10 + s * 0x18) / 4];
                var f = regs[s / 4] >> Shift(s);
                Connections[s].Set(((f & 32) != 0 && (cr & 16) != 0) || ((f & 16) != 0 && (cr & 8) != 0));
            }
        }

        private readonly IMachine machine;
        private uint[] regs, reload;
    }
}
