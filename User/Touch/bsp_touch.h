#ifndef __BSP_TOUCH_H
#define __BSP_TOUCH_H

/* ============================================================================
 * 文件：bsp_touch.h
 * 作用：XPT2046 电阻触摸屏（你说的"2046"）的引脚定义 + 对外接口
 *
 * ── 电阻触摸屏怎么工作 ────────────────────────────────────────────────────
 *   屏上贴着一层透明电阻膜。手指按下时，上下两层膜在触点处导通。
 *   XPT2046 是一颗专用芯片：给它在 X 方向加电压，它测出触点电压 → 换算成 X 坐标；
 *   再在 Y 方向加电压，测出 Y 坐标。它内部就是个 12 位 ADC + SPI 接口。
 *
 * ── 接线（野火指南者原理图，触摸线和 LCD 共用排座）──────────────────────
 *   DCLK = PE0  → 时钟（主机给）
 *   DIN  = PE2  → 主机发命令给 XPT2046（MOSI）
 *   DOUT = PE4  → XPT2046 回传数据给主机（MISO）
 *   CS   = PD13 → 片选
 *   PENIRQ = PE3 → 触摸中断脚：没按=高，按下=低（本驱动用轮询读它）
 *   ★ 这些脚和 LCD 的 FSMC 数据线不冲突（LCD 用 PE7~15 / PD 其他脚）。
 *
 * ── 为什么用"软件模拟 SPI" ───────────────────────────────────────────────
 *   这几个脚不是硬件 SPI 引脚，所以我们用普通 IO 手动一高一低地"翻转"
 *   时钟线和数据线，一位一位地收发——叫 bit-banging（软件模拟）。
 *   速度比硬件 SPI 慢，但触屏采样一次只要几十微秒，完全够用。
 * ==========================================================================*/

#include "stm32f10x.h"

/* 原始坐标范围：XPT2046 是 12 位 ADC，输出 0~4095 */
#define TOUCH_RAW_MAX     ( 4095U )

/* 屏幕像素尺寸（和 LCD 一致，用于把原始坐标映射成屏幕坐标）*/
#define TOUCH_SCREEN_W    ( 240U )
#define TOUCH_SCREEN_H    ( 320U )

/**
  * @brief 初始化触摸引脚（时钟/数据/片选推挽输出，IRQ 上拉输入）
  */
void TOUCH_Init(void);

/**
  * @brief 检测当前是否有触摸按下
  * @retval 1 = 按下；0 = 没按
  */
uint8_t TOUCH_IsPressed(void);

/**
  * @brief 读取一次原始 X/Y 坐标（12 位 ADC 值，0~4095）
  * @param  x  : 存 X 原始值
  * @param  y  : 存 Y 原始值
  * @note   内部会连读几次取平均，滤掉抖动。只有按下的读数才有效。
  */
void TOUCH_ReadRaw(uint16_t *x, uint16_t *y);

/**
  * @brief 读取映射后的屏幕坐标（0~239, 0~319）
  * @param  x  : 存屏幕 X（像素）
  * @param  y  : 存屏幕 Y（像素）
  * @note   ★ 校准：电阻屏装上时有轻微偏差，下面 4 个宏是校准系数。
  *         如果点左上角发现坐标不对，调这几个值即可。
  *         默认按"原始 X 从左到右、原始 Y 从上到下"映射。
  */
#define TOUCH_X_SCALE   ( (float)TOUCH_SCREEN_W / (float)TOUCH_RAW_MAX )
#define TOUCH_Y_SCALE   ( (float)TOUCH_SCREEN_H / (float)TOUCH_RAW_MAX )
void TOUCH_ReadXY(uint16_t *x, uint16_t *y);

#endif /* __BSP_TOUCH_H */
