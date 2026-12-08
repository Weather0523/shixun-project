#include "bsp_beep.h"
#include "bsp_delay.h"

/**
  * @brief  初始化蜂鸣器控制引脚 PA8
  * @note   PA8 驱动 NPN 三极管基极，配置为推挽输出，初始输出低电平（不响）。
  */
void BEEP_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(BEEP_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = BEEP_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_GPIO_PORT, &GPIO_InitStructure);

    BEEP_OFF();
}

/**
  * @brief  蜂鸣器鸣叫指定时长（阻塞）
  * @param  ms: 鸣叫时长，单位 ms
  */
void BEEP_Sound(uint16_t ms)
{
    BEEP_ON();
    Delay_ms(ms);
    BEEP_OFF();
}
