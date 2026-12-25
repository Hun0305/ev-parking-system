/* PC 테스트용 CMSIS-RTOS2 대역. 구현은 test_alert_command.c 에 있다. */
#ifndef STUB_CMSIS_OS_H
#define STUB_CMSIS_OS_H

#include <stdint.h>

typedef enum { osOK = 0, osErrorResource = -3 } osStatus_t;
typedef enum { osTimerOnce = 0, osTimerPeriodic = 1 } osTimerType_t;
typedef void *osMessageQueueId_t;
typedef void *osTimerId_t;
typedef void (*osTimerFunc_t)(void *argument);
typedef struct { const char *name; } osMessageQueueAttr_t;
typedef struct { const char *name; } osTimerAttr_t;

#define osWaitForever 0xFFFFFFFFu

osMessageQueueId_t osMessageQueueNew(uint32_t count, uint32_t size,
                                     const osMessageQueueAttr_t *attr);
osStatus_t osMessageQueuePut(osMessageQueueId_t id, const void *msg,
                             uint8_t prio, uint32_t timeout);
osStatus_t osMessageQueueGet(osMessageQueueId_t id, void *msg, uint8_t *prio,
                             uint32_t timeout);
osTimerId_t osTimerNew(osTimerFunc_t func, osTimerType_t type, void *argument,
                       const osTimerAttr_t *attr);
osStatus_t osTimerStart(osTimerId_t id, uint32_t ticks);
osStatus_t osTimerStop(osTimerId_t id);

#endif
