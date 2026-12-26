/*
 * lora_frame.c 수신 해석기의 PC 단위 테스트.
 *
 * 링버퍼와 시각만 대역으로 바꾸고 펌웨어 소스를 그대로 컴파일한다.
 */
#include "lora_e22.h"
#include "lora_frame.h"

#include <stdio.h>
#include <string.h>

/* ---- 대역 -------------------------------------------------------------- */

static uint32_t now_ms = 1000;
uint32_t HAL_GetTick(void) { return now_ms; }

static uint8_t ring[4096];
static size_t ring_head, ring_tail;
bool LoRa_RingPop(uint8_t *out)
{
  if (ring_tail == ring_head) return false;
  *out = ring[ring_tail++];
  return true;
}

bool LoRa_IsConfigured(void) { return true; }
HAL_StatusTypeDef LoRa_Send(const uint8_t *buf, uint16_t len)
{
  (void)buf; (void)len;
  return HAL_OK;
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

static void receive(const uint8_t *data, size_t len)
{
  memcpy(&ring[ring_head], data, len);
  ring_head += len;
}

static size_t make_frame(uint8_t *out, uint32_t seq)
{
  static const char line[] = "ALERT:HALL01:LED:ON:1";
  return LoRaFrame_Encode(out, LORA_FRAME_MAX_LEN, LORA_MSG_ALERT_COMMAND, seq,
                          (const uint8_t *)line, (uint16_t)strlen(line));
}

static void receive_frame(uint32_t seq)
{
  uint8_t frame[LORA_FRAME_MAX_LEN];
  receive(frame, make_frame(frame, seq));
}

/* 길이 칸이 최대값(200)으로 깨져서 뒤가 오지 않는 머리말 */
static void receive_broken_header(void)
{
  static const uint8_t header[] = {0xAA, 0x55, 0x02, 0x02, 0, 0, 0, 1, 0, 200};
  receive(header, sizeof(header));
}

/* 10ms 마다 확인하는 태스크처럼 ms 동안 돌리고, 받은 순번을 seqs 에 모은다 */
static uint32_t seqs[32];
static int poll_for(uint32_t ms)
{
  static char line[LORA_FRAME_MAX_PAYLOAD + 1];
  int count = 0;
  for (uint32_t t = 0; t <= ms; t += 10u, now_ms += 10u)
  {
    uint32_t seq;
    while (LoRaFrame_Poll(line, sizeof(line), NULL, &seq) != 0u)
    {
      CHECK(strcmp(line, "ALERT:HALL01:LED:ON:1") == 0);
      if (count < 32) seqs[count] = seq;
      count++;
    }
  }
  return count;
}

/* ---- 테스트 ------------------------------------------------------------ */

static void test_whole_frame(void)
{
  receive_frame(7);
  CHECK(poll_for(0) == 1 && seqs[0] == 7u);
}

/* 늦게 나눠 와도 100ms 넘게 끊기지 않으면 한 프레임으로 받는다 */
static void test_split_frame(void)
{
  uint8_t frame[LORA_FRAME_MAX_LEN];
  size_t len = make_frame(frame, 8);
  receive(frame, 5);
  CHECK(poll_for(80) == 0);
  receive(&frame[5], 15);
  CHECK(poll_for(80) == 0);
  receive(&frame[20], len - 20u);
  CHECK(poll_for(0) == 1 && seqs[0] == 8u);
}

static void test_bad_crc_then_good_frame(void)
{
  uint8_t frame[LORA_FRAME_MAX_LEN];
  size_t len = make_frame(frame, 1);
  frame[12] ^= 0x01u;
  receive(frame, len);
  receive_frame(2);
  CHECK(poll_for(0) == 1 && seqs[0] == 2u);
}

/* 고친 버그: 뒤에 온 명령이 200바이트가 다 찰 때까지 묶였다 */
static void test_broken_length_then_one_frame(void)
{
  receive_broken_header();
  CHECK(poll_for(20) == 0);
  receive_frame(3);
  CHECK(poll_for(150) == 1 && seqs[0] == 3u);
}

/* 고친 버그: 조립 버퍼가 차면 앞쪽을 밀어내 정상 명령이 사라졌다 */
static void test_broken_length_then_many_frames(void)
{
  receive_broken_header();
  for (uint32_t i = 0; i < 20u; i++) receive_frame(100u + i);
  CHECK(poll_for(150) == 20);
  for (uint32_t i = 0; i < 20u; i++) CHECK(seqs[i] == 100u + i);
}

static void test_noise_is_skipped(void)
{
  static const uint8_t noise[] = {0x00, 0xAA, 0xAA, 0x55, 0xFF, 0x13, 0xAA};
  receive(noise, sizeof(noise));
  receive_frame(4);
  CHECK(poll_for(150) == 1 && seqs[0] == 4u);
}

int main(void)
{
  static const struct { const char *name; void (*run)(void); } tests[] = {
    {"온전한 프레임", test_whole_frame},
    {"나눠서 온 프레임", test_split_frame},
    {"CRC 가 틀린 프레임 뒤", test_bad_crc_then_good_frame},
    {"길이가 깨진 프레임 뒤 1개", test_broken_length_then_one_frame},
    {"길이가 깨진 프레임 뒤 20개", test_broken_length_then_many_frames},
    {"잡음 뒤", test_noise_is_skipped},
  };
  const int total = (int)(sizeof(tests) / sizeof(tests[0]));
  int failed_tests = 0;

  for (int i = 0; i < total; i++)
  {
    const int before = failures;
    ring_head = ring_tail = 0;
    tests[i].run();
    ring_head = ring_tail = 0;
    (void)poll_for(300);   /* 남은 조각을 비워 다음 테스트에 섞이지 않게 한다 */
    const int ok = (failures == before);
    if (!ok) failed_tests++;
    printf("[%s] %s\n", ok ? "통과" : "실패", tests[i].name);
  }
  printf("LoRa 수신: %d개 중 %d개 실패\n", total, failed_tests);
  return failed_tests != 0;
}
