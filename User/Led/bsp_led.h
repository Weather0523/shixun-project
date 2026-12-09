#ifndef __BSP_LED_H
#define __BSP_LED_H

#include "stm32f10x.h"

/* 板载 RGB LED 的连接（野火 F103 指南者，原理图 D3 / RGBLED_5MM）：
 *   三只 LED 的阳极共接 3V3，阴极各自经限流电阻接到 MCU：
 *     LED_R -- R26 -- PB5
 *     LED_G -- R24 -- PB0
 *     LED_B -- R44 -- PB1
 * => 引脚输出【低电平】点亮，输出高电平熄灭。
 *    注意：这与蜂鸣器（高电平响）的极性正好相反，别写反。
 */
#define LED_GPIO_CLK     RCC_APB2Periph_GPIOB
#define LED_GPIO_PORT    GPIOB

#define LED_R_PIN        GPIO_Pin_5
#define LED_G_PIN        GPIO_Pin_0
#define LED_B_PIN        GPIO_Pin_1
#define LED_ALL_PIN      (uint16_t)(LED_R_PIN | LED_G_PIN | LED_B_PIN)

/* 低电平点亮 */
#define LED_ON_LEVEL     Bit_RESET
#define LED_OFF_LEVEL    Bit_SET

/* 对象级接口（三色一起控制，够作业用；要单色控制直接用下面的宏） */
void    LED_GPIO_Config(void);
void    LED_AllOn(void);
void    LED_AllOff(void);
uint8_t LED_Toggle(void);          /* 返回切换后的状态：1=亮 0=灭 */

/* 单色控制 */
void    LED_On(uint16_t pins);
void    LED_Off(uint16_t pins);

#endif /* __BSP_LED_H */
