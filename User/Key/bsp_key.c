#include "bsp_key.h"
#include "bsp_delay.h"

/* ============================================================================
 * 文件：bsp_key.c
 * 作用：把"人按了一下按键"这件事，变成程序能看懂的一个事件
 *
 * ── 为什么需要"消抖" ────────────────────────────────────────────────────
 * 按键内部是两片金属簧片。手指按下去的瞬间，簧片会在几毫秒内反复弹跳十几次，
 * 电平是 高-低-高-低... 这样抖着变成高。如果程序每次读到高就当成"按了一次"，
 * 按一下可能被识别成七八次。
 * 解决办法：读第一次为高后不急着下结论，等 20ms（弹跳早已结束）再读一次，
 *           两次都是高才算真按下。这叫"软件消抖"。
 * ==========================================================================*/

/**
  * @brief  初始化按键的两个引脚
  * @note   配成"浮空输入"，因为板上已经焊了 4.7K 下拉电阻，
  *         电平由外部电路决定，MCU 内部不需要再做上/下拉。
  */
void KEY_GPIO_Config(void)
{
    /* GPIO_InitTypeDef 是库里定义的结构体，作用是把要配的几项一次传进去：
     *   GPIO_Pin   ：要配置哪几个引脚（可以用 | 一次配多个）
     *   GPIO_Mode  ：引脚工作模式（输入/输出、推挽/开漏、是否需要内部上下拉）
     *   GPIO_Speed ：输出速度档位；配成输入时这一项无效，但结构体忘了赋初值
     *                里面的垃圾值会被用上，所以习惯上都填一下。
     * 这些变量是在栈上临时用的，不需要赋完整初值也能编译，但不赋会用随机值。 */
    GPIO_InitTypeDef GPIO_InitStructure;

    /* 第一步：开时钟。
     * 这一步最容易被漏掉，漏了的现象是"代码没错、引脚就是不响应"。
     * STM32 每个外设都有独立时钟开关，GPIOA 和 GPIOC 都在 APB2 总线上，
     * 所以用 RCC_APB2PeriphClockCmd。两个按键在两个不同端口，用 | 一起开。 */
    RCC_APB2PeriphClockCmd(KEY1_GPIO_CLK | KEY2_GPIO_CLK, ENABLE);

    /* 第二步：填参数。
     * GPIO_Mode_IN_FLOATING = 浮空输入：引脚处于高阻状态，不推高也不拉低，
     * 电平完全由外部电路（这里就是那颗 4.7K 下拉电阻）决定。
     * 为什么不配内部下拉？外部已有 4.7K 下拉，内部再并一个 40K 只是浪费，
     * 而且板上已有硬件拉低，功能上完全一致。 */
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_IN_FLOATING;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;

    /* 第三步：把参数真正写进寄存器。
     * 注意 GPIO_Init() 一次只处理一个端口，所以两个按键要调两次，
     * 中间只改 GPIO_Pin 这一项，其他字段沿用。 */
    GPIO_InitStructure.GPIO_Pin = KEY1_GPIO_PIN;
    GPIO_Init(KEY1_GPIO_PORT, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin = KEY2_GPIO_PIN;
    GPIO_Init(KEY2_GPIO_PORT, &GPIO_InitStructure);
}

/**
  * @brief  扫描按键（阻塞式）：确认按下并等待松开后返回 KEY_PRESSED
  * @param  GPIOx: 按键所在端口，如 GPIOA
  * @param  GPIO_Pin: 按键引脚，如 GPIO_Pin_0
  * @retval KEY_PRESSED : 检测到一次完整的"按下再松开"
  *         KEY_RELEASED: 当前没有有效按键动作
  * @note   一次动作只返回一次，调用方不需要自己去记"上次是不是按着"。
  *         代价是这个函数会卡住等松手，期间 CPU 干不了别的事。
  */
KeyState_t KEY_Scan(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin)
{
    /* ── 第一步：先看有没有人按 ──────────────────────────────────────────
     * GPIO_ReadInputDataBit 读的是"引脚上真实的电平"（输入数据寄存器），
     * 返回 Bit_SET(1) 或 Bit_RESET(0)。
     * 只要不是"按下应该有的电平"，就说明没按，直接返回，不往下走。
     * 这一步让没按键时的扫描几乎没有开销（不会白等 20ms）。 */
    if (GPIO_ReadInputDataBit(GPIOx, GPIO_Pin) != KEY_ON_LEVEL)
    {
        return KEY_RELEASED;
    }

    /* ── 第二步：等 20ms 再确认一次（消抖）──────────────────────────────
     * 20ms 是经验值：机械按键的弹跳通常在 5~15ms 内结束。
     * 如果 20ms 后还是按下电平，说明是真按住了，不是抖出来的毛刺。 */
    Delay_ms(20);
    if (GPIO_ReadInputDataBit(GPIOx, GPIO_Pin) != KEY_ON_LEVEL)
    {
        return KEY_RELEASED;
    }

    /* ── 第三步：等手指松开 ──────────────────────────────────────────────
     * 这一步是最容易被漏掉、但必须有的。
     * 因为主循环是 while(1) 飞速转的，手指按住的那 0.2 秒里，
     * 函数已经被调用了几万次。如果没有这一步，就会连续返回几万次"按下了"，
     * 蜂鸣器会被反复触发、LED 会疯狂闪烁。
     *
     * 这里的写法是"死等"：只要还按着，就一值在原地转圈什么也不干。
     * 笨，但对单个按键足够可靠：按一次，只产生一个事件。
     *
     * 注意延时 20ms 是等松手瞬间的弹跳也结束，防止回弹被当成新的一次按下。 */
    while (GPIO_ReadInputDataBit(GPIOx, GPIO_Pin) == KEY_ON_LEVEL)
    {
        /* 空循环，等松手 */
    }
    Delay_ms(20);

    return KEY_PRESSED;
}

/**
  * @brief  立即读取按键当前是否被按住（不消抖、不等待）
  * @retval 1 = 正按着   0 = 没按
  * @note   和 KEY_Scan 的区别只有一句：它不做任何等待，读完立刻返回。
  *         所以可以放在"已经在跑长动作"的循环里反复调用，不会把流程卡住。
  *         代价是没有消抖，如果用来判断"按了一下"，可能把抖动算成多次，
  *         需要调用方自己连续采样两次以上再下结论。
  */
uint8_t KEY_IsPressed(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin)
{
    /* 三元运算符：条件成立取冒号前的值，否则取后面的值。
       这样一行就能把 Bit_SET/Bit_RESET 翻译成 1/0。 */
    return (GPIO_ReadInputDataBit(GPIOx, GPIO_Pin) == KEY_ON_LEVEL) ? 1U : 0U;
}

/*********************************************END OF FILE**********************/
