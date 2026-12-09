#include "bsp_led.h"

/**
  * @brief  初始化 RGB LED 三个引脚为推挽输出，并先全部熄灭
  * @note   低电平点亮，所以初始化后要把引脚置高才算"灭"
  */
void LED_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(LED_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = LED_ALL_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(LED_GPIO_PORT, &GPIO_InitStructure);

    LED_AllOff();
}

/**
  * @brief  指定颜色点亮（低电平）
  * @param  pins: LED_R_PIN / LED_G_PIN / LED_B_PIN 或它们的按位或
  */
void LED_On(uint16_t pins)
{
    GPIO_ResetBits(LED_GPIO_PORT, pins);
}

/**
  * @brief  指定颜色熄灭（高电平）
  */
void LED_Off(uint16_t pins)
{
    GPIO_SetBits(LED_GPIO_PORT, pins);
}

/**
  * @brief  三色全亮（混成偏白，最显眼）
  */
void LED_AllOn(void)
{
    LED_On(LED_ALL_PIN);
}

/**
  * @brief  三色全灭
  */
void LED_AllOff(void)
{
    LED_Off(LED_ALL_PIN);
}

/**
  * @brief  三色整体翻转：亮变灭、灭变亮
  * @note   状态直接读输出寄存器，不在模块里另存变量，
  *         这样别处改了引脚状态也不会与内部记录不一致。
  * @retval 1 = 翻转后为亮，0 = 翻转后为灭
  */
uint8_t LED_Toggle(void)
{
    if ((GPIO_ReadOutputData(LED_GPIO_PORT) & LED_ALL_PIN) == 0U)
    {
        /* 当前是低电平（亮）-> 灭 */
        LED_AllOff();
        return 0U;
    }

    LED_AllOn();
    return 1U;
}

/*********************************************END OF FILE**********************/
