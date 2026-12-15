#include "bsp_systick.h"

/* ============================================================================
 * 文件：bsp_systick.c
 * 作用：把 SysTick 配成一个“每 1ms 打断 CPU 一次”的定时器
 *
 * ── 数字怎么来的 ────────────────────────────────────────────────────────
 *   主频 72MHz = 每秒 7200 万次时钟。
 *   想 1ms 中断一次：72000000 / 1000 = 72000 个时钟 = 1ms。
 *   SysTick 是 24 位“倒计时”计数器，装载值写 72000-1 = 71999，
 *   它从 71999 数到 0 正好 72000 拍，也就是 1ms，然后自动重装、再来一轮。
 *
 *   库函数 SysTick_Config(ticks) 帮我们把这三件事一次做完：
 *     ① LOAD = ticks-1   ② 打开中断    ③ 启动计数器
 *   我们要做的只是写好中断服务函数 SysTick_Handler()（在 stm32f10x_it.c 里）。
 * ==========================================================================*/

/* 全局毫秒计数，初值 0。定义在 .c 里，头文件用 extern 声明给别的文件用。 */
volatile uint32_t g_sysTickMs = 0U;

/**
  * @brief  初始化 SysTick：1ms 中断一次
  * @note   SystemCoreClock 是系统主频（Engineer 启动时 SystemInit() 设成 72000000）。
  *         SystemCoreClock/1000 = 72000，正好是 1ms 的时钟数。
  */
void SysTick_Init(void)
{
    g_sysTickMs = 0U;   /* 从 0 开始数 */

    /* 若返回非 0，说明装载值超过 24 位范围，配置失败——正常 72000 不会失败。
       真失败了就停在这里死循环，方便调试时发现（而不是带病运行）。 */
    if (SysTick_Config(SystemCoreClock / 1000U) != 0U)
    {
        while (1)
        {
        }
    }
}

/**
  * @brief  读取开机至今经过的毫秒数
  */
uint32_t SysTick_GetTick(void)
{
    return g_sysTickMs;
}

/**
  * @brief  毫秒计数 +1
  * @note   中断服务函数要“短平快”，这里只做一条加法，几纳秒就结束。
  *         真正的“500ms 到了要干嘛”放在主循环里判断，不写在中断里。
  */
void SysTick_IncTick(void)
{
    g_sysTickMs++;
}

/**
  * @brief  SysTick 中断服务函数：每 1ms 被硬件调用一次
  * @note   ★ 为什么写在这个文件，而不是 stm32f10x_it.c？
  *         本工程的 stm32f10x_it.c 没有加入 Keil 工程，不参与编译。
  *         而启动文件 startup_stm32f10x_hd.s 里有一个【弱定义】的同名空函数，
  *         如果我们不提供强定义，链接的就是那个空函数，计数永远不会 +1，
  *         500ms 闪烁也就完全失效。
  *         在这里定义同名函数（强符号），链接器会自动覆盖启动文件的弱定义。
  *         函数名 SysTick_Handler 是固定的，必须和启动文件里的向量表名字一致。
  */
void SysTick_Handler(void)
{
    SysTick_IncTick();
}
