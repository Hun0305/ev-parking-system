# 입차 사진과 DB 초기화

일반 주차면의 입차 사진은 `PARKING_ENTRY_IMAGE` 종류로 저장됩니다. 서버는 시작할 때 이전 버전 DB에
없는 열을 추가한 뒤 기본 데이터를 넣습니다.

코드: [`HallParkingService.cpp`](../Pi_Server/src/sensor/HallParkingService.cpp),
[`EvidenceCaptureWorker.cpp`](../Pi_Server/src/parking/EvidenceCaptureWorker.cpp),
[`EventDatabaseTimer.cpp`](../Pi_Server/src/database/EventDatabaseTimer.cpp)

## 사진이 저장되는 과정

1. 점유가 확정되면 `HallParkingService`가 주차면 종류를 확인합니다.
2. 일반 주차면이면 `scheduleParkingEntry()`, 전기차 주차면이면 `scheduleSession()`으로 촬영을 예약합니다.
3. `EvidenceCaptureWorker`가 카메라에서 사진을 받아 파일로 저장합니다.
4. 주차면 종류에 맞는 `EventDatabase` 함수가 사진 종류를 확인하고 DB에 기록합니다.

| 주차면 | 사진 종류 | 저장 함수 |
|---|---|---|
| 일반 | `PARKING_ENTRY_IMAGE` | `insertHallCaptureImage()` |
| 전기차 | `OCCUPANCY_START_EVIDENCE`, `OVERSTAY_EVIDENCE` | `insertEvidenceImage()` |

`insertHallCaptureImage()`의 허용 목록에 `PARKING_ENTRY_IMAGE`가 빠져 있어 일반 주차면 사진이 기록되지
않던 문제를 고쳤습니다. 사진 종류를 추가할 때는 촬영 코드와 저장 함수의 허용 목록을 함께 바꿔야 합니다.

## DB 초기화 순서

`CREATE TABLE IF NOT EXISTS`는 이미 있는 테이블에 새 열을 추가하지 않습니다. 그래서 초기화 순서가 중요합니다.

1. 이전 버전의 `VEHICLE` 테이블에 `is_reference` 열이 없으면 추가합니다.
2. 테이블과 인덱스를 만들고 기본 데이터를 넣습니다. 기본 데이터가 `is_reference`를 사용합니다.
3. 나머지 변경을 적용합니다. 이때 `PARKING_SESSION`의 인덱스는 해당 테이블과 열이 있을 때만 만듭니다.

3번의 조건은 인증이나 화재 기능만 쓰는 DB를 위한 것입니다. 이런 DB에는 `PARKING_SESSION`이 없을 수 있습니다.
