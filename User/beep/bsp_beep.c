#include "bsp_beep.h"
#include "bsp_delay.h"

/* ============================================================================
 * 文件：bsp_beep.c
 * 作用：控制 PA8 输出高/低电平，从而让蜂鸣器响或不响
 *
 * 这里是整个工程最"薄"的一层：只负责一个引脚的电平。
 * 不掺任何业务逻辑（不知道"按哪个键要响"），所以很好改、也很好换。
 * ==========================================================================*/

/**
  * @brief  初始化蜂鸣器控制引脚 PA8
  * @note   配成推挽输出，初始输出低电平（不响）。
  */
void BEEP_GPIO_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    /* 第一步：开 GPIOA 的时钟。不开时钟，后面写寄存器都不会生效 */
    RCC_APB2PeriphClockCmd(BEEP_GPIO_CLK, ENABLE);

    /* 第二步：填参数
     *   GPIO_Mode_Out_PP = 推挽输出（Push-Pull）：
     *     输出高时引脚主动接到 3.3V，输出低时主动接到 GND，能推能拉，
     *     驱动能力强，适合直接带动三极管基极、LED 这类负载。
     *     与之相对的是"开漏输出"，只能拉低、高电平要靠外部上拉电阻。
     *   GPIO_Speed_50MHz = 引脚电平翻转速度档位。
     *     蜂鸣器是毫秒级的开关，理论上用最低档就够；
     *     这里填 50MHz 是因为它对功能没有任何影响，只是缩短了上升沿，
     *     波形更干净。速度档位越高，电磁干扰也略大，属可接受范围。 */
    GPIO_InitStructure.GPIO_Pin   = BEEP_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(BEEP_GPIO_PORT, &GPIO_InitStructure);

    /* 第三步：先把引脚拉低，保证上电那一刻蜂鸣器是安静的。
     * 这一步不能省：GPIO 上电默认是浮空输入，电平不确定，
     * 万一刚好是高，开机就会"嘀"一声。 */
    BEEP_OFF();
}

/**
  * @brief  蜂鸣器鸣叫指定时长，然后自动停
  * @param  ms: 鸣叫时长，单位 ms
  * @note   阻塞式：函数返回时时间一定已经过去了。
  *         现在的主程序没用它（改成按键切换了），保留下来方便做提示音。
  */
void BEEP_Sound(uint16_t ms)
{
    BEEP_ON();       /* 引脚置高 -> 三极管导通 -> 响 */
    Delay_ms(ms);    /* 保持 ms 毫秒                  */
    BEEP_OFF();      /* 引脚拉低 -> 三极管截止 -> 停  */
}

/**
  * @brief  蜂鸣器开/关翻转：原来响就停，原来停就响
  * @retval 1 = 翻转后正在响，0 = 翻转后已停
  * @note   这里有个细节值得学：判断当前状态时读的是【输出数据寄存器】
  *         GPIO_ReadOutputDataBit，而不是读引脚电平 GPIO_ReadInputDataBit。
  *         因为它记录的正是"我们最后一次写给引脚的值"，不会被外部电路干扰。
  */
uint8_t BEEP_Toggle(void)
{
    /* GPIO_ReadOutputDataBit 返回上一次写进输出寄存器的值：
       Bit_SET(1) 说明现在是高电平，也就是正在响 -> 该让它停了。 */
    if (GPIO_ReadOutputDataBit(BEEP_GPIO_PORT, BEEP_GPIO_PIN) == Bit_SET)
    {
        BEEP_OFF();
        return 0U;   /* 报告：现在是停的 */
    }

    /* 否则说明当前是低电平（停着）-> 让它响起来 */
    BEEP_ON();
    return 1U;       /* 报告：现在在响 */
}

/*********************************************END OF FILE**********************/
