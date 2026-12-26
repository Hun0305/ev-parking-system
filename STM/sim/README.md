# 가상 보드 시험

실제 보드 없이 STM32 펌웨어(ELF)를 PC에서 그대로 돌립니다. [Renode](https://renode.io)가
Cortex-M4 명령을 실행하므로 FreeRTOS 태스크 전환과 인터럽트가 함께 동작합니다.
HAL과 RTOS를 가짜로 바꾸는 PC 단위 테스트로는 볼 수 없는 문제를 찾는 용도입니다.

```bash
./run.sh                # STM1, STM2 시험
./run.sh known_issues   # 아직 고치지 않은 문제 재현(실패가 정상)
```

`arm-none-eabi-gcc`와 Renode 1.16.1의 `renode-test`가 필요합니다. 다른 위치에 있으면
`RENODE_TEST`로 경로를 줍니다. 자세한 결과는 `build/result1`, `build/result2`에 남습니다.

## 직접 만든 부품 모델

| 파일 | 흉내 내는 것 | 만든 이유 |
|---|---|---|
| `models/TimedUsart.cs` | 전송 속도에 맞춘 송수신, 1바이트 수신 버퍼, 오버런 | 기본 모델은 송신이 0초에 끝나고 오버런이 없음 |
| `models/E22Module.cs` | LoRa 모듈의 설정 명령, M0/M1, AUX, 패킷 끊김 | 부팅 때 설정 응답이 필요함 |
| `models/FlameAdc.cs` | 64Hz로 변환하는 ADC1 | F4용 외부 트리거 모델이 없음 |
| `models/CircularDma.cs` | DMA2 순환 수신 | 기본 모델이 순환 모드를 지원하지 않음 |

## 믿을 수 있는 범위

CPU는 1클럭에 명령 하나를 실행한다고 가정합니다. 플래시 대기, 버스 지연, 전파 충돌,
전기적 잡음은 다루지 않습니다. 따라서 실행 순서와 논리 문제를 찾는 데 쓰고,
µs 단위 타이밍과 무선 성능은 실제 보드에서 확인해야 합니다.

## 아직 고치지 않은 문제 (`known_issues.robot`)

1. **콘솔(USART2) 수신이 꺼질 수 있음:** `printf` 송신이 HAL 잠금을 쥔 짧은 순간에 수신
   인터럽트가 걸리면 `HAL_UART_Receive_IT`가 `HAL_BUSY`를 돌려주고 수신이 다시 걸리지
   않습니다. LoRa(USART1)에는 재무장 코드가 있지만 USART2에는 없습니다. 타이밍에 따라
   달라서 STM1에서만 재현됩니다.
2. **길이가 깨진 LoRa 프레임 뒤의 명령이 사라짐:** 길이 칸만큼 바이트가 올 때까지 시간 제한
   없이 기다리고, 버퍼가 차면 해석하기 전에 앞쪽을 버립니다.
3. **STM2는 부팅 뒤 5초 동안 LoRa 명령을 처리하지 않음:** 하트비트를 어긋내는
   `osDelay`가 LoRa 수신 처리와 같은 태스크에 있습니다.
