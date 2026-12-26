/* Parses the Pi's AlertCommand lines and drives the plate-illumination
 * LEDs. See alert_command.h for the wire format and the ISR/task split
 * rationale. */
#include "alert_command.h"

#include "main.h"
#include "usart.h"
#include "cmsis_os.h"

#include <string.h>
#include <stdint.h>
#include <stdio.h>   /* ALERT_DEBUG_LOG */
#include "sensor_protocol.h"   /* SENSOR_HALL_COUNT / SENSOR_HALL_BASE */

#define ALERT_LINE_MAX 48

/* 처리를 기다리는 명령을 최대 몇 줄 쌓아둘지. 보드 하나가 LED 2개를 맡고
 * 촬영 한 번에 ON/OFF 두 줄이 오므로 동시에 밀리는 건 4줄 정도다. 그 두 배로
 * 잡았다. FreeRTOS 힙을 8 x 48 = 384 B 와 큐 관리용 약간만큼 쓴다. */
#define ALERT_QUEUE_DEPTH 8U

/* Pi's OFF is not guaranteed to arrive (link drop, Pi restart mid-capture),
 * so each LED forces itself off this long after its own last ON if nothing
 * else says otherwise. Must stay comfortably above PLATE_LED_SETTLE_MS +
 * worst-case capture time on the Pi side -- see the "STM32 페일세이프"
 * section of Pi_Server/docs/UART_LORA_PROTOCOL.md, which currently assumes
 * this exact value. Keep the two in sync if this changes. */
#define ALERT_LED_FAILSAFE_MS 5000U

/* 1 = 수신한 명령의 수락/거부를 USART2 콘솔에 남긴다.
 * Pi 링크가 LoRa 로 옮겨가면서 USART2 는 콘솔 전용이라 프로토콜을 오염시키지
 * 않는다. 하행이 안 먹을 때 원인을 가르는 유일한 단서라 기본으로 켜둔다. */
#define ALERT_DEBUG_LOG 1

/* 1 = 번호판 LED 4개 중 하나라도 켜지면 보드 내장 LED(LD2, PA5)도 같이 켠다.
 *
 * 번호판 LED 는 PA0/PA1/PA4/PB0 에 외부로 다는 부품이라, 아직 안 달았거나
 * 배선이 잘못돼 있으면 명령이 정상 처리돼도 눈에 보이는 변화가 없다.
 * 그때 "명령이 안 먹은 것"과 "LED 가 없는 것"을 구분하려면 이 미러가 필요하다.
 * 실배치 때는 0 으로 두면 된다. */
#define ALERT_MIRROR_LD2 1

/* Slot order matches sensor_protocol.c's HALL01..HALL04 numbering (n-1). */
static GPIO_TypeDef *const led_port_[4] = {
  PLATE_LED1_GPIO_Port, PLATE_LED2_GPIO_Port, PLATE_LED3_GPIO_Port,
  PLATE_LED4_GPIO_Port
};
static const uint16_t led_pin_[4] = {
  PLATE_LED1_Pin, PLATE_LED2_Pin, PLATE_LED3_Pin, PLATE_LED4_Pin
};

/* Touched from both AlertCommand_Task (TaskCommandRX) and
 * AlertCommand_FailsafeCallback (FreeRTOS Timer Service Task). Each element
 * is a single uint8_t set/checked as a plain flag, never read-modify-write
 * across the two sites, so a race just picks one of two harmless outcomes
 * (LED ends up on with a fresh timer, or off) -- not worth a mutex for a
 * flag this simple, same call the rest of this file makes elsewhere. */
static volatile uint8_t led_on_[4] = {0};

static osTimerId_t failsafe_timer_[4];
static const osTimerAttr_t failsafe_timer_attr_[4] = {
  {.name = "plateLed1FailsafeTimer"},
  {.name = "plateLed2FailsafeTimer"},
  {.name = "plateLed3FailsafeTimer"},
  {.name = "plateLed4FailsafeTimer"},
};

typedef struct {
  char text[ALERT_LINE_MAX];
} AlertLine_t;

/* 완성된 명령 줄이 도착 순서대로 쌓이는 큐. 넣는 쪽은 USART2 ISR 과 LoRa
 * 태스크, 꺼내는 쪽은 AlertCommand_Task 하나다.
 *
 * 예전에는 한 칸짜리 버퍼 + 세마포어였다. 태스크가 꺼내기 전에 다음 줄이
 * 오면 앞의 명령이 덮여 사라졌고, 꺼내는 복사 도중에 ISR 이 새 줄을 쓰면
 * 두 줄이 섞일 수도 있었다. 큐는 복사를 커널이 보호하므로 둘 다 없다. */
static osMessageQueueId_t line_queue_;
static const osMessageQueueAttr_t line_queue_attr_ = {
  .name = "alertLineQueue"
};

/* 큐가 가득 차 버린 줄 수. 진단용이라 ISR 과 태스크가 동시에 올리다 하나쯤
 * 덜 세는 것은 감수한다. */
static volatile uint32_t dropped_lines_;

/* ISR-only state: only AlertCommand_OnByteReceived touches these, so no
 * locking is needed even though it runs at IRQ priority. */
static char line_buf_[ALERT_LINE_MAX];
static size_t line_len_;
static uint8_t line_overflow_;

static void AlertCommand_FailsafeCallback(void *argument)
{
  uint32_t slot = (uint32_t)(uintptr_t)argument;
  if (slot >= SENSOR_HALL_COUNT) return;
  if (led_on_[slot])
  {
    HAL_GPIO_WritePin(led_port_[slot], led_pin_[slot], GPIO_PIN_RESET);
    led_on_[slot] = 0U;

#if ALERT_MIRROR_LD2
    {
      uint8_t any = 0U;
      for (unsigned i = 0; i < SENSOR_HALL_COUNT; i++) any |= led_on_[i];
      HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin,
                        any ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
#endif
  }
}

void AlertCommand_Init(void)
{
  line_queue_ = osMessageQueueNew(ALERT_QUEUE_DEPTH, sizeof(AlertLine_t),
                                  &line_queue_attr_);
  for (uint32_t slot = 0U; slot < SENSOR_HALL_COUNT; slot++)
  {
    failsafe_timer_[slot] = osTimerNew(AlertCommand_FailsafeCallback,
                                       osTimerOnce, (void *)(uintptr_t)slot,
                                       &failsafe_timer_attr_[slot]);
  }
}

void AlertCommand_StartReceive(void)
{
  /* HAL_UART_Receive_IT 를 쓰지 않는다. 그 함수는 한 번 받을 때마다 다시
   * 걸어야 하는데, 태스크의 printf(HAL_UART_Transmit)가 같은 핸들의 잠금을
   * 쥔 순간이면 HAL_BUSY 로 거절되고 그 뒤로 수신이 영영 꺼진다. 수신
   * 인터럽트를 한 번 켜 두고 USART2_IRQHandler 가 직접 읽으면 다시 걸 일이
   * 없다. */
  __HAL_UART_ENABLE_IT(&huart2, UART_IT_RXNE);
}

void AlertCommand_SubmitLine(const char *line, uint16_t len)
{
  if (line == NULL) return;
  if (len >= ALERT_LINE_MAX) len = ALERT_LINE_MAX - 1U;

  AlertLine_t item = {0};   /* 남는 자리가 0 이라 항상 '\0' 으로 끝난다 */
  memcpy(item.text, line, len);

  /* ISR 에서도 불리므로 기다리지 않는다(timeout 0). 가득 차 있으면 새 줄을
   * 버린다. 버려진 게 OFF 면 페일세이프 타이머가 대신 끄고, ON 이면 그
   * 촬영만 조명 없이 찍힌다. */
  if (osMessageQueuePut(line_queue_, &item, 0U, 0U) != osOK)
  {
    dropped_lines_++;
  }
}

void AlertCommand_OnByteReceived(uint8_t byte)
{
  const char received = (char)byte;

  if (received == '\n')
  {
    if (!line_overflow_)
    {
      size_t len = line_len_;
      if (len > 0U && line_buf_[len - 1U] == '\r') len--;
      AlertCommand_SubmitLine(line_buf_, (uint16_t)len);
    }
    line_len_ = 0U;
    line_overflow_ = 0U;
    return;
  }

  if (line_len_ < ALERT_LINE_MAX - 1U)
  {
    line_buf_[line_len_++] = received;
  }
  else
  {
    /* Drop bytes past the limit and wait for the terminator to resync,
     * instead of parsing whatever garbage happens to precede it. */
    line_overflow_ = 1U;
  }
}

/* id/id_len is the substring between the first two ':' -- not
 * NUL-terminated, so length is checked explicitly rather than assumed. */
static int MatchHallSlot(const char *id, size_t id_len)
{
  if (id_len != 6U) return -1;
  if (strncmp(id, "HALL", 4) != 0) return -1;
  if (id[4] < '0' || id[4] > '9' || id[5] < '0' || id[5] > '9') return -1;
  int n = (id[4] - '0') * 10 + (id[5] - '0');

  /* 센서 번호는 노드를 가로질러 전역 고유하다(STM1=01,02 / STM2=03,04).
   * 이 보드 담당 범위가 아니면 무시한다 -- 같은 채널을 두 노드가 듣고 있어서
   * 상대 노드로 가는 명령도 여기까지 도달한다. 그때 슬롯 번호를 로컬
   * 인덱스로 잘못 접으면 엉뚱한 LED 가 켜진다. */
  int local = n - (int)SENSOR_HALL_BASE;
  if (local < 0 || local >= (int)SENSOR_HALL_COUNT) return -1;
  return local;
}

/* Parses "ALERT:<sensorId>:LED:<ON|OFF>[:<anything>]". Anything after the
 * ON/OFF token (the Pi's sequence number) is accepted but not read -- see
 * alert_command.h. Returns the slot index (0-3) and sets *is_on, or returns
 * -1 if the line doesn't match (unknown id, malformed, HEARTBEAT, etc.). */
static int ParseAlertLine(const char *line, uint8_t *is_on)
{
  const char *p = line;
  if (strncmp(p, "ALERT:", 6) != 0) return -1;
  p += 6;

  const char *id_start = p;
  const char *sep = strchr(p, ':');
  if (sep == NULL) return -1;
  const int slot = MatchHallSlot(id_start, (size_t)(sep - id_start));
  if (slot < 0) return -1;
  p = sep + 1;

  if (strncmp(p, "LED:", 4) != 0) return -1;
  p += 4;

  if (strncmp(p, "ON", 2) == 0 && (p[2] == '\0' || p[2] == ':'))
  {
    *is_on = 1U;
    return slot;
  }
  if (strncmp(p, "OFF", 3) == 0 && (p[3] == '\0' || p[3] == ':'))
  {
    *is_on = 0U;
    return slot;
  }
  return -1;
}

void AlertCommand_Task(void)
{
  for (;;)
  {
    AlertLine_t item;
    if (osMessageQueueGet(line_queue_, &item, NULL, osWaitForever) != osOK)
    {
      continue;
    }

    uint8_t is_on = 0U;
    const int slot = ParseAlertLine(item.text, &is_on);

#if ALERT_DEBUG_LOG
    /* 명령이 어디서 끊기는지 로그 없이는 알 수 없다. LED 가 안 켜질 때
     * "전파가 안 왔다 / 파싱이 실패했다 / GPIO 는 움직였는데 LED 가 안 달려
     * 있다" 를 가르는 게 이 한 줄이다. */
    if (slot < 0)
    {
      printf("# ALERT 거부: \"%s\"\r\n", item.text);
    }
    else
    {
      printf("# ALERT 수락: slot=%d(%s) %s -> %s\r\n",
             slot + 1,
             (slot == 0) ? "PA0" : (slot == 1) ? "PA1" :
             (slot == 2) ? "PA4" : "PB0",
             is_on ? "ON" : "OFF",
             is_on ? "핀 HIGH" : "핀 LOW");
    }

    static uint32_t reported_drops;
    const uint32_t drops = dropped_lines_;
    if (drops != reported_drops)
    {
      reported_drops = drops;
      printf("# ALERT 큐 넘침: 누적 %lu줄 버림\r\n", (unsigned long)drops);
    }
#endif

    if (slot < 0) continue;

    if (is_on)
    {
      if (!led_on_[slot])
      {
        HAL_GPIO_WritePin(led_port_[slot], led_pin_[slot], GPIO_PIN_SET);
        led_on_[slot] = 1U;
      }
      /* Already-on ON just refreshes the failsafe window -- osTimerStart on
       * a running one-shot timer restarts it (CMSIS-RTOS2), matching the
       * "같은 센서에 ON이 연속으로 오면 타이머만 갱신" rule in
       * UART_LORA_PROTOCOL.md. */
      osTimerStart(failsafe_timer_[slot], ALERT_LED_FAILSAFE_MS);
    }
    else if (led_on_[slot])
    {
      HAL_GPIO_WritePin(led_port_[slot], led_pin_[slot], GPIO_PIN_RESET);
      led_on_[slot] = 0U;
      osTimerStop(failsafe_timer_[slot]);
    }
    /* else: OFF while already off -- ignored per protocol. */

#if ALERT_MIRROR_LD2
    {
      uint8_t any = 0U;
      for (unsigned i = 0; i < SENSOR_HALL_COUNT; i++) any |= led_on_[i];
      HAL_GPIO_WritePin(LD2_GPIO_Port, LD2_Pin,
                        any ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
#endif
  }
}
