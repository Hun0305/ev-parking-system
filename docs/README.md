# 기술 문서

시스템 전체 구조와, 통신·저장 코드에서 문제가 됐던 부분을 정리한 문서입니다.

| 문서 | 내용 |
|---|---|
| [시스템 구조](ARCHITECTURE.md) | 구성 요소, 데이터 흐름, 코드 위치 |
| [STM32 명령 수신](STM32_COMMAND_QUEUE.md) | LED 명령이 인터럽트에서 태스크로 전달되는 과정 |
| [Pi 서버 LoRa 수신](LORA_RECEIVE.md) | 프레임 해석과 깨진 데이터에서 회복하는 방법 |
| [입차 사진과 DB 초기화](ENTRY_IMAGE_AND_DB.md) | 일반 주차면 사진 저장, 이전 버전 DB 처리 |
| [검증 기록](VERIFICATION.md) | 테스트 실행 방법, 결과, 확인하지 못한 것 |
| [면접 예상 질문과 답변](PROJECT_QNA.md) | 문제 해결 과정, 설계 이유, 임베디드 기초 개념 |

폴더별 상세 문서는 [`STM/docs`](../STM/docs)와 [`Pi_Server/docs`](../Pi_Server/docs)에 있습니다.
