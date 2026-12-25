/*
 * alert_command.c 의 PC 단위 테스트.
 *
 * 펌웨어 소스를 고치지 않고 그대로 컴파일하고, HAL 과 RTOS 만 대역으로 바꾼다.
 * 공개 함수로 명령을 넣고 LED 핀 상태로만 판정하므로 내부 구현이 바뀌어도
 * 테스트는 그대로 쓴다.
 *
 * 대역이라 선점·인터럽트 타이밍은 검증하지 못한다. 그건 실제 보드에서 본다.
 */
#include "alert_command.h"
#include "board_config.h"
#include "cmsis_os.h"
#include "main.h"
#include "usart.h"

#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- HAL 대역 ---------------------------------------------------------- */

GPIO_TypeDef stub_gpioa;
GPIO_TypeDef stub_gpiob;
UART_HandleTypeDef huart2;

void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state)
{
  if (state == GPIO_PIN_SET) port->level |= pin;
  else port->level &= (uint16_t)~pin;
}

HAL_StatusTypeDef HAL_UART_Receive_IT(UART_HandleTypeDef *huart, uint8_t *data,
                                      uint16_t size)
{
  (void)size;
  huart->rx = data;
  return HAL_OK;
}

/* ---- RTOS 대역 --------------------------------------------------------- */

static jmp_buf task_blocked;   /* 태스크가 더 할 일이 없어 멈춘 지점 */

static struct {
  uint8_t *data;
  uint32_t capacity, item_size, head, count;
} queue;

osMessageQueueId_t osMessageQueueNew(uint32_t count, uint32_t size,
                                     const osMessageQueueAttr_t *attr)
{
  (void)attr;
  free(queue.data);
  memset(&queue, 0, sizeof(queue));
  queue.data = calloc(count, size);
  queue.capacity = count;
  queue.item_size = size;
  return &queue;
}

osStatus_t osMessageQueuePut(osMessageQueueId_t id, const void *msg,
                             uint8_t prio, uint32_t timeout)
{
  (void)id; (void)prio; (void)timeout;
  if (queue.count == queue.capacity) return osErrorResource;
  uint32_t tail = (queue.head + queue.count) % queue.capacity;
  memcpy(queue.data + tail * queue.item_size, msg, queue.item_size);
  queue.count++;
  return osOK;
}

osStatus_t osMessageQueueGet(osMessageQueueId_t id, void *msg, uint8_t *prio,
                             uint32_t timeout)
{
  (void)id; (void)prio; (void)timeout;
  if (queue.count == 0u) longjmp(task_blocked, 1);
  memcpy(msg, queue.data + queue.head * queue.item_size, queue.item_size);
  queue.head = (queue.head + 1u) % queue.capacity;
  queue.count--;
  return osOK;
}

typedef struct {
  osTimerFunc_t func;
  void *argument;
  uint32_t ticks;
  int running;
} FakeTimer;
static FakeTimer timers[8];
static uint32_t timer_count;

osTimerId_t osTimerNew(osTimerFunc_t func, osTimerType_t type, void *argument,
                       const osTimerAttr_t *attr)
{
  (void)type; (void)attr;
  FakeTimer *t = &timers[timer_count++];
  *t = (FakeTimer){.func = func, .argument = argument};
  return t;
}

osStatus_t osTimerStart(osTimerId_t id, uint32_t ticks)
{
  FakeTimer *t = id;
  t->ticks = ticks;
  t->running = 1;
  return osOK;
}

osStatus_t osTimerStop(osTimerId_t id)
{
  ((FakeTimer *)id)->running = 0;
  return osOK;
}

/* ---- 도구 -------------------------------------------------------------- */

static int failures;
#define CHECK(cond)                                                      \
  do {                                                                   \
    if (!(cond)) {                                                       \
      printf("  실패 %s:%d: %s\n", __FILE__, __LINE__, #cond);           \
      failures++;                                                        \
    }                                                                    \
  } while (0)

static void setup(void)
{
  /* 펌웨어 안의 점등 상태는 테스트가 끝나도 남는다. 페일세이프로 모두 끈다. */
  for (uint32_t i = 0; i < timer_count; i++) timers[i].func(timers[i].argument);
  stub_gpioa.level = 0;
  stub_gpiob.level = 0;
  timer_count = 0;
  AlertCommand_Init();
  AlertCommand_StartReceive();
}

/* USART2 로 한 바이트씩 들어오는 상황 */
static void uart_receive(const char *text)
{
  for (; *text != '\0'; text++)
  {
    *huart2.rx = (uint8_t)*text;
    AlertCommand_OnByteReceived();
  }
}

/* LoRa 처럼 완성된 줄이 들어오는 상황 */
static void lora_receive(const char *line)
{
  AlertCommand_SubmitLine(line, (uint16_t)strlen(line));
}

/* 밀린 명령을 다 처리하고 다시 잠들 때까지 태스크를 돌린다 */
static void run_task(void)
{
  if (setjmp(task_blocked) == 0) AlertCommand_Task();
}

static int led(int slot)
{
  return (stub_gpioa.level & (slot == 0 ? PLATE_LED1_Pin : PLATE_LED2_Pin)) != 0;
}

/* 보드마다 담당 센서 번호가 달라서(STM1=01,02 / STM2=03,04) 줄을 만들어 쓴다 */
static const char *cmd(int slot, const char *state, const char *end)
{
  static char lines[4][64];
  static int next;
  char *line = lines[next++ % 4];
  snprintf(line, sizeof(lines[0]), "ALERT:HALL%02u:LED:%s:1%s",
           (unsigned)(BOARD_HALL_BASE + (unsigned)slot), state, end);
  return line;
}

/* ---- 테스트 ------------------------------------------------------------ */

static void test_on_and_off(void)
{
  uart_receive(cmd(0, "ON", "\r\n"));
  run_task();
  CHECK(led(0) && !led(1));
  CHECK(timers[0].running && timers[0].ticks == 5000u);

  uart_receive(cmd(0, "OFF", "\r\n"));
  run_task();
  CHECK(!led(0) && !timers[0].running);
}

/* 고친 버그: 태스크가 돌기 전에 두 번째 명령이 오면 첫 번째가 사라졌다 */
static void test_back_to_back_uart_commands(void)
{
  uart_receive(cmd(0, "ON", "\r\n"));
  uart_receive(cmd(1, "ON", "\r\n"));
  run_task();
  CHECK(led(0));
  CHECK(led(1));
}

static void test_uart_and_lora_back_to_back(void)
{
  uart_receive(cmd(0, "ON", "\r\n"));
  lora_receive(cmd(1, "ON", ""));
  run_task();
  CHECK(led(0));
  CHECK(led(1));
}

static void test_commands_run_in_arrival_order(void)
{
  lora_receive(cmd(0, "ON", ""));
  lora_receive(cmd(0, "OFF", ""));
  lora_receive(cmd(1, "OFF", ""));
  lora_receive(cmd(1, "ON", ""));
  run_task();
  CHECK(!led(0));
  CHECK(led(1));
}

/* 큐가 넘쳐도 먼저 온 명령은 지키고, 비운 뒤에는 다시 정상으로 받는다 */
static void test_overflow_keeps_earlier_commands(void)
{
  lora_receive(cmd(0, "ON", ""));
  for (int i = 0; i < 100; i++) lora_receive(cmd(1, "OFF", ""));
  run_task();
  CHECK(led(0));

  lora_receive(cmd(1, "ON", ""));
  run_task();
  CHECK(led(1));
}

/* OFF 가 유실돼도 타이머가 끈다 */
static void test_failsafe_turns_led_off(void)
{
  uart_receive(cmd(1, "ON", "\r\n"));
  run_task();
  CHECK(led(1) && timers[1].running);
  timers[1].func(timers[1].argument);
  CHECK(!led(1));
}

static void test_invalid_lines_are_ignored(void)
{
  lora_receive("");
  lora_receive("ALERT:HALL99:LED:ON:1");
  lora_receive("ALERT:HALL0:LED:ON:1");
  lora_receive("SENSOR:STM1:HALL01:OCCUPIED:1");
  lora_receive(cmd(0, "ONLY", ""));
  run_task();
  CHECK(!led(0) && !led(1));
}

/* 너무 긴 줄은 통째로 버리고, 다음 줄부터 다시 정상으로 읽는다 */
static void test_long_uart_line_is_dropped(void)
{
  uart_receive(cmd(0, "ON", ""));
  for (int i = 0; i < 100; i++) uart_receive("9");
  uart_receive("\r\n");
  uart_receive(cmd(1, "ON", "\r\n"));
  run_task();
  CHECK(!led(0));
  CHECK(led(1));
}

int main(void)
{
  static const struct { const char *name; void (*run)(void); } tests[] = {
    {"켜기와 끄기", test_on_and_off},
    {"UART 명령 연속 수신", test_back_to_back_uart_commands},
    {"UART 와 LoRa 연속 수신", test_uart_and_lora_back_to_back},
    {"도착 순서대로 처리", test_commands_run_in_arrival_order},
    {"큐가 넘칠 때", test_overflow_keeps_earlier_commands},
    {"5초 페일세이프", test_failsafe_turns_led_off},
    {"잘못된 명령 무시", test_invalid_lines_are_ignored},
    {"너무 긴 줄 버리기", test_long_uart_line_is_dropped},
  };
  const int total = (int)(sizeof(tests) / sizeof(tests[0]));
  int failed_tests = 0;

  for (int i = 0; i < total; i++)
  {
    const int before = failures;
    setup();
    tests[i].run();
    const int ok = (failures == before);
    if (!ok) failed_tests++;
    printf("[%s] %s\n", ok ? "통과" : "실패", tests[i].name);
  }
  printf("%s: %d개 중 %d개 실패\n", BOARD_NODE_ID, total, failed_tests);
  return failed_tests != 0;
}
