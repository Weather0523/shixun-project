#include "bsp_key.h"
#include "bsp_delay.h"

/**
  * @brief  初始化按键 GPIO
  * @note   按键外部已有 4.7K 下拉电阻，MCU 端配置为浮空输入即可，
  *         不能配成下拉输入（会与外部下拉并联，不影响功能但没必要）。
  */
void KEY_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    RCC_APB2PeriphClockCmd(KEY1_GPIO_CLK | KEY2_GPIO_CLK, ENABLE);

    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_IN_FLOATING;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;

    GPIO_InitStructure.GPIO_Pin = KEY1_GPIO_PIN;
    GPIO_Init(KEY1_GPIO_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = KEY2_GPIO_PIN;
    GPIO_Init(KEY2_GPIO_PORT, &GPIO_InitStructure);
}

/**
  * @brief  扫描按键（阻塞式）：确认按下并等待松开后返回 KEY_PRESSED
  * @param  GPIOx: 按键所在端口
  * @param  GPIO_Pin: 按键引脚
  * @retval KEY_PRESSED: 检测到一次完整的按下-松开动作
  *         KEY_RELEASED: 当前没有有效按键动作
  * @note   一次动作只返回一次，调用方无需再做状态机处理。
  */
KeyState_t KEY_Scan(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin)
{
    /* 第一步：判断是否按下 */
    if (GPIO_ReadInputDataBit(GPIOx, GPIO_Pin) != KEY_ON_LEVEL)
    {
        return KEY_RELEASED;
    }

    /* 第二步：20ms 消抖后再次确认 */
    Delay_ms(20);
    if (GPIO_ReadInputDataBit(GPIOx, GPIO_Pin) != KEY_ON_LEVEL)
    {
        return KEY_RELEASED;
    }

    /* 第三步：等待按键松开，避免一次按下被重复识别 */
    while (GPIO_ReadInputDataBit(GPIOx, GPIO_Pin) == KEY_ON_LEVEL)
    {
    }
    Delay_ms(20);

    return KEY_PRESSED;
}

/**
  * @brief  立即读取按键当前是否处于按下状态（不消抖、不等待）
  * @retval 1: 正在按下   0: 未按下
  * @note   外层需要自己连续采样两次以上来抗干扰。
  */
uint8_t KEY_IsPressed(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin)
{
    return (GPIO_ReadInputDataBit(GPIOx, GPIO_Pin) == KEY_ON_LEVEL) ? 1U : 0U;
}
