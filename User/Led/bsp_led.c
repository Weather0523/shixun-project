#include "bsp_led.h"

/* ============================================================================
 * 文件：bsp_led.c
 * 作用：控制 PB5/PB0/PB1 三个引脚的电平，让 RGB LED 亮起来或熄灭
 *
 * 记住一句话就能写对这一层：
 *   引脚输出低电平（0）-> LED 亮；输出高电平（1）-> LED 灭。
 * 因为三只 LED 的正极都接在 3V3 上，只有引脚比 3V3 低才有电流流过。
 * ==========================================================================*/

/**
  * @brief  初始化 RGB LED 的三个引脚为推挽输出，并先全部熄灭
  * @note   低电平点亮，所以初始化完成后要把引脚置高，才算"灭"的状态。
  */
void LED_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    /* 第一步：开 GPIOB 的时钟。
     * STM32 的每个外设（包括每个 GPIO 端口）都有独立的时钟开关，
     * 不打开就直接写寄存器，写进去也不会生效 —— 这是新手最常见的"代码对但不亮"。 */
    RCC_APB2PeriphClockCmd(LED_GPIO_CLK, ENABLE);

    /* 第二步：填参数
     *   GPIO_Pin   = LED_ALL_PIN：三个引脚一次配完（用 | 拼在一起的位掩码）。
     *   GPIO_Mode  = GPIO_Mode_Out_PP：推挽输出，能主动输出高和低，
     *                驱动 LED 这种负载没问题。
     *   GPIO_Speed = GPIO_Speed_50MHz：翻转速度档位，对静态点亮没有影响。 */
    GPIO_InitStructure.GPIO_Pin   = LED_ALL_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;

    /* 第三步：把上面三项真正写进寄存器 */
    GPIO_Init(LED_GPIO_PORT, &GPIO_InitStructure);

    /* 第四步：先熄灭。
     * GPIO 刚上电默认是浮空输入，电平不确定，不先置高可能一开机就亮着。 */
    LED_AllOff();
}

/**
  * @brief  点亮指定颜色
  * @param  pins: LED_R_PIN / LED_G_PIN / LED_B_PIN，或多个用 | 连起来
  * @note   GPIO_ResetBits 是"把指定引脚清 0（输出低电平）"。
  *         因为低电平点亮，所以"点亮"反而要用 Reset（清零）这个函数，
  *         看着别扭，但这是由硬件极性决定的。
  */
void LED_On(uint16_t pins)
{
    GPIO_ResetBits(LED_GPIO_PORT, pins);
}

/**
  * @brief  熄灭指定颜色
  * @note   对应地，"熄灭"要用 GPIO_SetBits 把引脚置 1（输出高电平）。
  */
void LED_Off(uint16_t pins)
{
    GPIO_SetBits(LED_GPIO_PORT, pins);
}

/**
  * @brief  三色全亮（红绿蓝同时亮，混出来偏白，肉眼最明显）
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
  * @brief  亮/灭整体翻转一次
  * @retval 1 = 翻转后是亮的，0 = 翻转后是灭的
  * @note   怎么知道当前是亮还是灭？这里读的是【输出数据寄存器】
  *         GPIO_ReadOutputData()，它保存的是"我们最后一次写给引脚的值"。
  *
  *         为什么不在模块里自己存一个 uint8_t state 变量记着？
  *         因为一旦别的地方（比如 LED_On）直接改了引脚，那个变量就和实际
  *         状态对不上了，之后翻转就会错。直接问寄存器，永远和设备真实状态一致。
  */
uint8_t LED_Toggle(void)
{
    /* 把端口 B 的输出寄存器整体读出来，再用 & LED_ALL_PIN 只看这三个位。
       结果是 0 说明三位全是 0 -> 三个引脚都是低电平 -> 当前亮着。 */
    if ((GPIO_ReadOutputData(LED_GPIO_PORT) & LED_ALL_PIN) == 0U)
    {
        LED_AllOff();   /* 亮着 -> 灭 */
        return 0U;
    }

    LED_AllOn();        /* 灭着 -> 亮 */
    return 1U;
}

/*********************************************END OF FILE**********************/
