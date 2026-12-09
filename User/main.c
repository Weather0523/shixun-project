#include "stm32f10x.h"
#include "bsp_key.h"
#include "bsp_beep.h"
#include "bsp_led.h"

/**
  * @brief  主函数
  * @note   K1(PA0)  ：按一下 LED 亮，再按一下灭
  *         K2(PC13) ：按一下蜂鸣器响，再按一下停
  *
  *         两个按键互相独立（各自一个 if，不是 if/else if），
  *         所以 LED 亮着的时候照样可以开关蜂鸣器。
  *
  *         全程没有用到任何硬件定时器（TIM）：
  *         蜂鸣器一直是"引脚给高就持续响"，不需要 PWM 也不需要计时；
  *         唯一的等待是 KEY_Scan() 里的 20ms 消抖，用的是 SysTick。
  */
int main(void)
{
    BEEP_GPIO_Config();
    LED_GPIO_Config();
    KEY_GPIO_Config();

    /* 上电状态：灯灭、蜂鸣器静音 */
    LED_AllOff();
    BEEP_OFF();

    while (1)
    {
        /* K1：LED 亮/灭切换 */
        if (KEY_Scan(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == KEY_PRESSED)
        {
            LED_Toggle();
        }

        /* K2：蜂鸣器 响/停 切换 */
        if (KEY_Scan(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == KEY_PRESSED)
        {
            BEEP_Toggle();
        }
    }
}

/*********************************************END OF FILE**********************/
