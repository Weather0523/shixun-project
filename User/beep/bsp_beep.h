#ifndef __BSP_BEEP_H
#define __BSP_BEEP_H

#include "stm32f10x.h"

/* 蜂鸣器在原理图中的连接（野火 F103 指南者）：
 *   PA8(BEEP) --R19(1K)--> Q4(S8050, NPN) 基极，R12(10K) 基极下拉
 *   Q4 发射极接 GND，集电极接 BEEP1 负极；BEEP1 正极接 3V3，D6(IN4148) 续流
 * => PA8 输出高电平，Q4 导通，蜂鸣器响；输出低电平则停。高电平有效。
 */
#define BEEP_GPIO_CLK    RCC_APB2Periph_GPIOA
#define BEEP_GPIO_PORT   GPIOA
#define BEEP_GPIO_PIN    GPIO_Pin_8

/* 输出高/低电平控制三极管 */
#define BEEP_ON()        GPIO_SetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)
#define BEEP_OFF()       GPIO_ResetBits(BEEP_GPIO_PORT, BEEP_GPIO_PIN)

void    BEEP_GPIO_Config(void);
void    BEEP_Sound(uint16_t ms);
uint8_t BEEP_Toggle(void);          /* 返回切换后的状态：1=响 0=停 */

#endif /* __BSP_BEEP_H */
