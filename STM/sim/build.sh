#!/bin/bash
# 사용법: build.sh <1|2> [STM/STM 폴더]   결과: build/stm<1|2>/fw.elf
# CubeIDE 없이 arm-none-eabi-gcc 로 같은 소스를 빌드한다.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
board=${1:?1 또는 2}
src=$(cd "${2:-$here/../STM}" && pwd)
out=${OUT:-$here/build/stm$board}
mkdir -p "$out"
cd "$src"
rtos=Middlewares/Third_Party/FreeRTOS/Source
export OUT_DIR=$out
export FLAGS="-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard \
-DUSE_HAL_DRIVER -DSTM32F401xE -DDEBUG -DARM_MATH_CM4 -D__FPU_PRESENT=1 -DBOARD_SELECT=BOARD_STM$board \
-ICore/Inc -IDrivers/CMSIS/DSP/Include -IDrivers/CMSIS/Device/ST/STM32F4xx/Include -IDrivers/CMSIS/Include \
-IDrivers/STM32F4xx_HAL_Driver/Inc -IDrivers/STM32F4xx_HAL_Driver/Inc/Legacy \
-I$rtos/CMSIS_RTOS_V2 -I$rtos/include -I$rtos/portable/GCC/ARM_CM4F \
-Os -g -std=gnu11 -ffunction-sections -fdata-sections --specs=nano.specs"
find Core Drivers Middlewares \( -name '*.c' -o -name '*.s' -o -name '*.S' \) |
  grep -vE 'DSP/(Source/(Filtering|Matrix|Statistics|Support|Controller)Functions|Projects|Examples|DSP_Lib_TestSuite)' |
  xargs -P"$(nproc)" -I{} sh -c '
    case {} in *.s|*.S) lang="-x assembler-with-cpp";; *) lang="";; esac
    arm-none-eabi-gcc $FLAGS -w $lang -c {} -o "$OUT_DIR/$(echo {} | tr / _).o"'
arm-none-eabi-gcc -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard "$out"/*.o \
  -T STM32F401RETX_FLASH.ld --specs=nosys.specs --specs=nano.specs -u _printf_float \
  -Wl,--gc-sections -static -Wl,--start-group -lc -lm -Wl,--end-group -o "$out/fw.elf" 2>"$out/link.log" ||
  { cat "$out/link.log"; exit 1; }
arm-none-eabi-size "$out/fw.elf"
