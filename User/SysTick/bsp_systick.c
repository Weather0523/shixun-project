#include "bsp_systick.h"
#include "app_mode.h"     /* APP_USE_FREERTOS：判断当前是不是 FreeRTOS 模式 */

/* ============================================================================
 * ★ FreeRTOS 模式下的 SysTick 归属（必读）
 * ----------------------------------------------------------------------------
 * SysTick 是 Cortex-M3 内核定时器，FreeRTOS 要用它产生系统节拍来调度任务，
 * 所以 port.c 里定义了自己的 SysTick_Handler（经 FreeRTOSConfig.h 映射）。
 * 如果本文件再定义一个同名函数，链接时会报“重复定义”。
 *
 * 解决办法：用 APP_USE_FREERTOS 条件编译——
 *   【FreeRTOS 模式】本文件不定义 SysTick_Handler，计数器也不再用软件维护；
 *                    SysTick_GetTick() 直接返回 FreeRTOS 的 xTaskGetTickCount()。
 *   【裸机模式】    一切照旧，本文件自己定义 SysTick_Handler 并维护 g_sysTickMs。
 * 这样同一套源码在两种模式下都能编译，功能也不变。
 * ==========================================================================*/
#if (APP_USE_FREERTOS != 0)
#include "FreeRTOS.h"
#include "task.h"
#endif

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

/* 全局毫秒计数，初值 0。定义在 .c 里，头文件用 extern 声明给别的文件用。
 * FreeRTOS 模式下这个变量不再被更新（节拍由内核管），保留定义只为兼容头文件声明。 */
volatile uint32_t g_sysTickMs = 0U;

/**
  * @brief  初始化 SysTick：1ms 中断一次
  * @note   SystemCoreClock 是系统主频（Engineer 启动时 SystemInit() 设成 72000000）。
  *         SystemCoreClock/1000 = 72000，正好是 1ms 的时钟数。
  */
void SysTick_Init(void)
{
#if (APP_USE_FREERTOS != 0)
    /* FreeRTOS 模式下 SysTick 由内核在 vTaskStartScheduler() 里自动配置，
     * 这里什么都不做，避免重复初始化。 */
    g_sysTickMs = 0U;
#else
    g_sysTickMs = 0U;   /* 从 0 开始数 */

    /* 若返回非 0，说明装载值超过 24 位范围，配置失败——正常 72000 不会失败。
       真失败了就停在这里死循环，方便调试时发现（而不是带病运行）。 */
    if (SysTick_Config(SystemCoreClock / 1000U) != 0U)
    {
        while (1)
        {
        }
    }
#endif
}

/**
  * @brief  读取开机至今经过的毫秒数
  */
uint32_t SysTick_GetTick(void)
{
#if (APP_USE_FREERTOS != 0)
    /* FreeRTOS 模式：读内核的节拍计数（configTICK_RATE_HZ=1000，单位正好是 ms） */
    return (uint32_t)xTaskGetTickCount();
#else
    return g_sysTickMs;
#endif
}

/**
  * @brief  毫秒计数 +1
  * @note   中断服务函数要“短平快”，这里只做一条加法，几纳秒就结束。
  *         真正的“500ms 到了要干嘛”放在主循环里判断，不写在中断里。
  */
void SysTick_IncTick(void)
{
#if (APP_USE_FREERTOS == 0)
    g_sysTickMs++;
#endif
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
/* FreeRTOS 模式下这个函数不编译：SysTick_Handler 由 port.c 提供。
 * 裸机模式下才编译，维持原来的 1ms 软件计数心跳。 */
#if (APP_USE_FREERTOS == 0)
void SysTick_Handler(void)
{
    SysTick_IncTick();
}
#endif
