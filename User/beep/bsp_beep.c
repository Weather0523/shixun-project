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

/**
  * @brief  蜂鸣器开/关翻转：响的变停、停的变响
  * @note   状态直接读输出寄存器，不在模块里另存变量，
  *         这样 BEEP_Sound() 之后也不会与内部记录不一致。
  * @retval 1 = 翻转后正在响，0 = 翻转后已停
  */
uint8_t BEEP_Toggle(void)
{
    if (GPIO_ReadOutputDataBit(BEEP_GPIO_PORT, BEEP_GPIO_PIN) == Bit_SET)
    {
        BEEP_OFF();
        return 0U;
    }

    BEEP_ON();
    return 1U;
}

/*********************************************END OF FILE**********************/

