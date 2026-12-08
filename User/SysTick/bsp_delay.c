#include "bsp_delay.h"

/**
  * @brief  基于 SysTick 的毫秒级延时（查询方式，不占用中断）
  * @param  ms: 延时时长，单位 ms
  * @note   SysTick 时钟源取 HCLK，SystemCoreClock 由 system_stm32f10x.c
  *         在 SystemInit() 中按 72MHz 初始化。
  */
void Delay_ms(uint32_t ms)
{
    uint32_t ticks;

    if (ms == 0) return;

    /* 1ms 需要的 SysTick 计数个数 */
    ticks = SystemCoreClock / 1000U;

    SysTick->LOAD = ticks - 1U;
    SysTick->VAL  = 0U;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

    while (ms--)
    {
        /* COUNTFLAG 在计数到 0 时由硬件置位，读取后自动清零 */
        while ((SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk) == 0U)
        {
        }
    }

    SysTick->CTRL = 0U;
}

/**
  * @brief  微秒级延时（空循环，用于按键消抖级别的短延时）
  * @param  us: 延时时长，单位 us
  */
void Delay_us(uint32_t us)
{
    uint32_t i;

    /* 72MHz 下每次循环约 8 个机器周期，约 0.11us，按比例缩放到 0.9 倍保证不短于标称值 */
    for (i = 0U; i < us * 8U; i++)
    {
        __NOP();
    }
}
