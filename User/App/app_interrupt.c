#include "app_mode.h"

/* ============================================================================
 * 文件：app_interrupt.c
 * 作用：【中断模式】—— 按键按下时由硬件“叫醒”CPU 去处理
 *
 * ── 什么叫“中断” ────────────────────────────────────────────────────────
 * CPU 不用一遍遍去问按键。它该干嘛干嘛（这里主循环是空转），
 * 按键一按下，电平变化通过 EXTI（外部中断）硬件自动打断 CPU，
 * CPU 立刻跳去执行“中断服务函数”，处理完再回来接着空转。
 *
 * 比喻：你不用一直去门口看快递。快递员按门铃（=中断），
 *       你听到铃响才去开门（=中断服务函数），平时该干嘛干嘛。
 *
 * ── 本文件用到的硬件资源 ────────────────────────────────────────────────
 *   K1 = PA0  -> EXTI_Line0  -> 中断函数 EXTI0_IRQHandler
 *   K2 = PC13 -> EXTI_Line13 -> 中断函数 EXTI15_10_IRQHandler
 *   按键按下是高电平（接 3V3），所以用【上升沿】触发（低变高的瞬间）。
 *
 * ── 关于“不用定时器” ───────────────────────────────────────────────────
 *   按键消抖需要一个短延时。本文件特意用【纯软件空循环】实现，
 *   没有用 TIM 定时器，也没有用 SysTick，严格满足“不用定时器”的要求。
 *   精度不高，但按键消抖这种毫秒级场合完全够用。
 *
 * 这个文件只有当 app_mode.h 里 APP_MODE = APP_MODE_INTERRUPT 时才编译。
 * ==========================================================================*/

#if (APP_MODE == APP_MODE_INTERRUPT)

#include "stm32f10x.h"
#include "bsp_key.h"
#include "bsp_led.h"
#include "bsp_beep.h"
#include "bsp_usart.h"
#include "app_control.h"

/* ── 纯软件毫秒延时（不依赖任何定时器）──────────────────────────────────
 * 原理：让 CPU 反复执行一个空循环，靠“数圈数”来耗掉时间。
 * volatile 关键字很关键：它逼编译器真的去执行这个循环，
 * 否则编译器会认为“这个循环什么也没干”而把它优化掉，延时就失效了。 */
static void APP_SoftwareDelayMs(uint32_t ms)
{
    volatile uint32_t i;

    while (ms--)
    {
        /* 72MHz 下，一次 volatile 循环约几个时钟周期，
         * 16000 次大约凑出 1ms。消抖不需要精确，够用即可。 */
        for (i = 0U; i < 16000U; i++)
        {
        }
    }
}

/**
  * @brief  中断模式初始化：把 K1/K2 配成外部中断源
  * @note   分四步：开 AFIO 时钟 -> 引脚映射到 EXTI 线 -> 配 EXTI -> 配 NVIC
  */
void APP_Key_Init(void)
{
    EXTI_InitTypeDef EXTI_InitStructure;
    NVIC_InitTypeDef NVIC_InitStructure;

    /* 第一步：开 AFIO 时钟。
     * EXTI 信号要从 GPIO 引脚“借道”AFIO 才能进中断控制器，
     * AFIO 不时钟的话，下面的 GPIO_EXTILineConfig 写了也不生效。
     * 很多新手的中断“完全不进”，八成就是漏了这一句。 */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_AFIO, ENABLE);

    /* 第二步：把引脚映射到 EXTI 线。
     * “PA0 的第 0 脚”接到“EXTI 第 0 线”；“PC13 的第 13 脚”接到“EXTI 第 13 线”。
     * 注意这里填的是“引脚号”(PinSource)，不是 GPIO_Pin_x 那个掩码。 */
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOA, GPIO_PinSource0);
    GPIO_EXTILineConfig(GPIO_PortSourceGPIOC, GPIO_PinSource13);

    /* 第三步：配置 EXTI 第 0 线（K1） */
    EXTI_InitStructure.EXTI_Line    = EXTI_Line0;              /* 哪条线 */
    EXTI_InitStructure.EXTI_Mode    = EXTI_Mode_Interrupt;     /* 产生中断，不是事件 */
    EXTI_InitStructure.EXTI_Trigger = EXTI_Trigger_Rising;     /* 上升沿：按下瞬间触发 */
    EXTI_InitStructure.EXTI_LineCmd = ENABLE;                  /* 使能这条线 */
    EXTI_Init(&EXTI_InitStructure);

    /* 第三步（续）：配置 EXTI 第 13 线（K2），参数一样，只换线号 */
    EXTI_InitStructure.EXTI_Line    = EXTI_Line13;
    EXTI_Init(&EXTI_InitStructure);

    /* 第四步：配置 NVIC（嵌套向量中断控制器），相当于给中断“开总闸 + 排优先级”。
     * 光配了 EXTI 还不够，NVIC 不使能的话，中断信号到不了 CPU。 */
    NVIC_InitStructure.NVIC_IRQChannel                   = EXTI0_IRQn;      /* K1 的中断通道 */
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 0x00;           /* 抢占优先级 */
    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 0x00;           /* 响应优先级 */
    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

    NVIC_InitStructure.NVIC_IRQChannel = EXTI15_10_IRQn;                   /* K2 的中断通道 */
    NVIC_Init(&NVIC_InitStructure);
}

/**
  * @brief  中断模式的主流程：空转，把活儿全交给中断服务函数
  * @note   这里 while(1) 里什么都不做，就是为了让 CPU 待着等中断。
  *         对比轮询版：那边 while(1) 里一直在 KEY_Scan 扫按键。
  */
void APP_MainLoop(void)
{
    while (1)
    {
        /* 按键的事情由下面的 EXTI0_IRQHandler / EXTI15_10_IRQHandler 用中断处理。
         * 主循环这里专心做两件“不需要被按键打断”的事：
         *   ① 检查 500ms 到了没，到了就换 LED 颜色
         *   ② 查串口有没有收到字符，收到就回显并执行 0~4 命令
         * 两件事都在 CTRL_Task() 里，查询式，不卡循环。 */
        CTRL_Task();
    }
}

/**
  * @brief  K1（PA0 / EXTI0）的中断服务函数
  * @note   函数名是固定的，必须和启动文件里的一致，写错了就不会被调用。
  */
void EXTI0_IRQHandler(void)
{
    /* 先确认是不是第 0 线的中断（一条中断通道可能有多条线共用时才需要细分） */
    if (EXTI_GetITStatus(EXTI_Line0) != RESET)
    {
        /* 中断标志必须软件清零，否则中断会“一直触发、出不来” */
        EXTI_ClearITPendingBit(EXTI_Line0);

        /* 软件消抖：等 20ms 让簧片弹跳结束 */
        APP_SoftwareDelayMs(20U);

        /* 再确认一次确实还按着（高电平），防止抖动造成误触发 */
        if (GPIO_ReadInputDataBit(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == KEY_ON_LEVEL)
        {
            CTRL_LED_Toggle();              /* 翻转 LED（和串口 '1'/'2' 同一套动作） */

            /* 等松手，避免按住期间被当成按了很多次 */
            while (GPIO_ReadInputDataBit(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == KEY_ON_LEVEL)
            {
            }
            APP_SoftwareDelayMs(20U);           /* 松手也消抖 */
        }

        /* 退出前再清一次：把等松手期间抖动产生的挂起标志一并清掉 */
        EXTI_ClearITPendingBit(EXTI_Line0);
    }
}

/**
  * @brief  K2（PC13 / EXTI13）的中断服务函数
  * @note   PC13 用的是 EXTI15_10 这条共用通道，所以函数名是 EXTI15_10_IRQHandler，
  *         进去后要判断具体是哪条线，这里只关心第 13 线。
  */
void EXTI15_10_IRQHandler(void)
{
    if (EXTI_GetITStatus(EXTI_Line13) != RESET)
    {
        EXTI_ClearITPendingBit(EXTI_Line13);

        APP_SoftwareDelayMs(20U);

        if (GPIO_ReadInputDataBit(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == KEY_ON_LEVEL)
        {
            CTRL_BEEP_Toggle();             /* 翻转蜂鸣器（和串口 '3'/'4' 同一套动作） */

            while (GPIO_ReadInputDataBit(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == KEY_ON_LEVEL)
            {
            }
            APP_SoftwareDelayMs(20U);
        }

        EXTI_ClearITPendingBit(EXTI_Line13);
    }
}

#endif /* (APP_MODE == APP_MODE_INTERRUPT) */
