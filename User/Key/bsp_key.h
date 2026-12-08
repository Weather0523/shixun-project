#ifndef __BSP_KEY_H
#define __BSP_KEY_H

#include "stm32f10x.h"

/* 按键在原理图中的连接（野火 F103 指南者）：
 *   KEY1 -> PA0   ：R7(1K) 串入，R4(4.7K) 下拉到 GND，K1 按下后接 3V3
 *   KEY2 -> PC13  ：R11(1K) 串入，R5(4.7K) 下拉到 GND，K2 按下后接 3V3
 * => 按键按下时为高电平，松开时为低电平
 */
#define KEY1_GPIO_CLK    RCC_APB2Periph_GPIOA
#define KEY1_GPIO_PORT   GPIOA
#define KEY1_GPIO_PIN    GPIO_Pin_0

#define KEY2_GPIO_CLK    RCC_APB2Periph_GPIOC
#define KEY2_GPIO_PORT   GPIOC
#define KEY2_GPIO_PIN    GPIO_Pin_13

/* 按键电平定义，与硬件一致：按下为高 */
#define KEY_ON_LEVEL     Bit_SET
#define KEY_OFF_LEVEL    Bit_RESET

typedef enum
{
    KEY_RELEASED = 0,
    KEY_PRESSED  = 1
} KeyState_t;

void       KEY_GPIO_Config(void);
KeyState_t KEY_Scan(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin);

/* 只读一次电平，不做消抖、不等松手。
 * 用于"播放过程中是否有键被按下"这类需要快速响应的场合。 */
uint8_t    KEY_IsPressed(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin);

#endif /* __BSP_KEY_H */
