# 시스템 구조

STM32 노드 두 대가 주차면 점유와 화재를 감지해 LoRa로 보고합니다. Raspberry Pi 서버는 이를 받아
사진을 찍고 기록하며, Qt 클라이언트가 상태와 경고를 보여 줍니다.

```mermaid
flowchart TB
  subgraph NODE["STM32 노드 (FreeRTOS)"]
    HALL["홀 센서<br/>GPIO 인터럽트"] --> TXQ["센서 이벤트 큐"]
    FLAME["불꽃 센서<br/>ADC DMA (STM1만)"] --> TXQ
    TXQ --> TX["LoRa 송신"]
    RX["LoRa 수신"] --> CMDQ["명령 큐"]
    CMDQ --> LED["번호판 조명 LED"]
  end
  subgraph PI["Raspberry Pi 서버 (C++20)"]
    LINK["LoRa 수신과 재연결"] --> SVC["점유·화재 처리"]
    SVC --> CAP["촬영·번호판 인식"]
    CAP --> DB[("SQLite")]
  end
  TX -- "센서 이벤트" --> LINK
  CAP -- "LED 명령 (LoRa)" --> RX
  CAM["카메라"] --> CAP
  SVC -- "MQTT / HTTP" --> QT["Qt 클라이언트"]
```

## 주차 한 건이 처리되는 순서

1. 홀 센서 값이 바뀌면 STM32가 `SENSOR:STM1:HALL01:OCCUPIED:142` 형식의 이벤트를 보냅니다.
2. Pi 서버가 LoRa 프레임의 길이와 CRC를 확인하고, 센서 번호를 주차면에 연결합니다.
3. 서버가 주차 세션을 만들고 촬영을 예약합니다.
4. 야간 촬영이면 서버가 촬영 직전에 LED ON, 직후에 LED OFF 명령을 보냅니다.
5. 사진과 번호판 판독 결과를 SQLite에 저장하고 클라이언트에 알립니다.

## STM32 태스크

모든 태스크의 우선순위는 `osPriorityNormal`로 같습니다. 센서를 기다리는 동안에는 세마포어나 큐에서
멈춰 있어 CPU를 쓰지 않습니다.

| 태스크 | 하는 일 | 깨어나는 조건 |
|---|---|---|
| `TaskHallSensor` | 점유 변화 판정 | GPIO 인터럽트가 세마포어를 줄 때 |
| `TaskFlameSensor` | 화재 판정 (STM1만) | ADC DMA 버퍼가 찰 때 |
| `TaskPacketTX` | 센서 이벤트 전송 | 이벤트 큐에 값이 들어올 때 |
| `TaskCommandRX` | LED 명령 처리 | 명령 큐에 줄이 들어올 때 |
| `defaultTask` | LoRa로 받은 프레임 조립 | 10ms마다 |

## 코드 위치

| 기능 | 파일 |
|---|---|
| 태스크와 큐 생성 | [`STM/STM/Core/Src/freertos.c`](../STM/STM/Core/Src/freertos.c) |
| LED 명령 수신 | [`STM/STM/Core/Src/alert_command.c`](../STM/STM/Core/Src/alert_command.c) |
| LoRa 프레임 해석 | [`Pi_Server/src/device/LoRaDriver.cpp`](../Pi_Server/src/device/LoRaDriver.cpp) |
| 수신 스레드와 재연결 | [`Pi_Server/src/device/SensorLinkManager.cpp`](../Pi_Server/src/device/SensorLinkManager.cpp) |
| 점유 처리와 촬영 예약 | [`Pi_Server/src/sensor/HallParkingService.cpp`](../Pi_Server/src/sensor/HallParkingService.cpp) |
| 촬영 작업 | [`Pi_Server/src/parking/EvidenceCaptureWorker.cpp`](../Pi_Server/src/parking/EvidenceCaptureWorker.cpp) |
| DB 저장과 이전 버전 처리 | [`Pi_Server/src/database/EventDatabaseTimer.cpp`](../Pi_Server/src/database/EventDatabaseTimer.cpp) |

프레임과 메시지 형식은 [UART / LoRa Link Protocol](../Pi_Server/docs/UART_LORA_PROTOCOL.md)에 있습니다.
