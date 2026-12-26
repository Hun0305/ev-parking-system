/* PC 테스트용 HAL 대역. 테스트하는 파일이 쓰는 만큼만 있다. */
#ifndef STUB_STM32F4XX_HAL_H
#define STUB_STM32F4XX_HAL_H

#include <stddef.h>
#include <stdint.h>

typedef enum { HAL_OK, HAL_ERROR, HAL_BUSY, HAL_TIMEOUT } HAL_StatusTypeDef;
typedef enum { GPIO_PIN_RESET, GPIO_PIN_SET } GPIO_PinState;
typedef struct { uint16_t level; } GPIO_TypeDef;
typedef struct { uint32_t enabled_it; } UART_HandleTypeDef;

extern GPIO_TypeDef stub_gpioa;
extern GPIO_TypeDef stub_gpiob;
#define GPIOA (&stub_gpioa)
#define GPIOB (&stub_gpiob)

#define GPIO_PIN_0 ((uint16_t)0x0001)
#define GPIO_PIN_1 ((uint16_t)0x0002)
#define GPIO_PIN_4 ((uint16_t)0x0010)
#define GPIO_PIN_5 ((uint16_t)0x0020)

void HAL_GPIO_WritePin(GPIO_TypeDef *port, uint16_t pin, GPIO_PinState state);
uint32_t HAL_GetTick(void);

#define UART_IT_RXNE 0x20u
#define __HAL_UART_ENABLE_IT(huart, it) ((huart)->enabled_it |= (it))

#endif
