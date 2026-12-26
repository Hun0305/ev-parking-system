// ADC1 모델. TIM2 TRGO(64Hz)마다 한 번 변환하고 DMA 를 요청하는, 이 펌웨어가
// 쓰는 구성만 흉내 낸다. 값은 시험에서 Level 로 준다(12비트).
using Antmicro.Renode.Core;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.Analog
{
    [AllowedTranslations(AllowedTranslation.ByteToDoubleWord | AllowedTranslation.WordToDoubleWord)]
    public class FlameAdc : IDoubleWordPeripheral, IKnownSize
    {
        public FlameAdc(IMachine machine, uint sampleRate = 64)
        {
            DMARequest = new GPIO();
            timer = new LimitTimer(machine.ClockSource, 1000000, this, "trgo", limit: 1000000 / sampleRate, enabled: true, eventEnabled: true, autoUpdate: true);
            timer.LimitReached += Convert;
            Reset();
        }

        public void Reset() { regs = new uint[0x400 / 4]; }

        public uint ReadDoubleWord(long offset) => offset == 0x4C ? Level & 0xFFF : regs[offset / 4];

        public void WriteDoubleWord(long offset, uint value) => regs[offset / 4] = value;

        public uint Level { get; set; } = 1300;    // 평소 주변광(실측 1220~1401)
        public uint Conversions { get; private set; }
        public GPIO DMARequest { get; }
        public long Size => 0x400;

        private void Convert()
        {
            var cr2 = regs[2];
            if((cr2 & 1) == 0 || (cr2 & (1 << 8)) == 0 || ((cr2 >> 28) & 3) == 0) return;
            Conversions++;
            DMARequest.Blink();
        }

        private readonly LimitTimer timer;
        private uint[] regs;
    }
}
