#ifndef __BSP_LCD_H
#define __BSP_LCD_H

/* ============================================================================
 * 文件：bsp_lcd.h
 * 作用：ILI9341 LCD 屏（240x320）的引脚定义 + 对外接口
 *
 * ── 这块屏是什么 ──────────────────────────────────────────────────────────
 *   3.2 寸 TFT 彩屏，驱动芯片 ILI9341（你说的"1394"就是它），
 *   分辨率 240 列 x 320 行，每个像素 16 位颜色（RGB565：红5 绿6 蓝5）。
 *   屏幕插在开发板的 LCD 排座上，用的是 STM32 的 FSMC 外设——
 *   FSMC 相当于"并口存储器控制器"，把屏幕当成一块 RAM 来写，
 *   写一次就是画一个点，比用普通 IO 一根根模拟快得多。
 *
 * ── 接线（来自野火指南者原理图，屏插在 FSMC LCD 排座上）────────────────
 *   FSMC_NE1  = PD7   → 片选 CS（选中这块屏）
 *   FSMC_A16  = PD11  → RS：0=写命令，1=写数据（★ 靠这根线区分命令/数据）
 *   FSMC_NWE  = PD5   → 写信号 WR
 *   FSMC_NOE  = PD4   → 读信号 RD
 *   FSMC_D0~D15       → 16 位数据线：
 *        D0=PD14  D1=PD15  D2=PD0  D3=PD1
 *        D4=PE7   D5=PE8   D6=PE9  D7=PE10
 *        D8=PE11  D9=PE12  D10=PE13 D11=PE14 D12=PE15
 *        D13=PD8  D14=PD9  D15=PD10
 *   LCD_RST   = PE1  → 复位（低电平复位）
 *   LCD_BL    = PD12 → 背光（高电平亮）
 *   ★ 这些引脚和触摸的 PE0/PE2/PE4/PD13 不冲突，可以两块驱动共存。
 * ==========================================================================*/

#include "stm32f10x.h"

/* ── FSMC 访问地址 ───────────────────────────────────────────────────────
 *   NE1 对应 FSMC Bank1 的第 1 块，基地址 0x60000000。
 *   RS 接在 FSMC_A16 上：A16=0 → 写命令；A16=1 → 写数据。
 *   ★ 注意一个容易踩的坑：FSMC 配成 16 位数据宽度时，FSMC 的 A16
 *     对应的是 CPU 地址总线的第 17 位（HADDR[17]），地址偏移是 1<<17 = 0x20000，
 *     不是 1<<16。这是硬件地址线错一位导致的，野火例程都用 0x60020000。
 *   于是：命令地址 = 基址 + 0        = 0x60000000
 *         数据地址 = 基址 + (1<<17) = 0x60020000
 *   要"写命令"就往命令地址写，要"写数据"就往数据地址写——就这么简单。 */
#define LCD_BASE_ADDR     ( 0x60000000UL )
#define LCD_CMD_ADDR      ( * ( volatile uint16_t * ) LCD_BASE_ADDR )
#define LCD_DATA_ADDR     ( * ( volatile uint16_t * ) ( LCD_BASE_ADDR + ( 1UL << 17 ) ) )

/* ── 屏幕尺寸 ───────────────────────────────────────────────────────────── */
#define LCD_WIDTH         ( 240U )
#define LCD_HEIGHT        ( 320U )

/* ── 常用颜色（RGB565 格式）─────────────────────────────────────────────
 *   16 位拆成 5-6-5：高 5 位红、中 6 位绿、低 5 位蓝。
 *   数值越大该颜色越亮，所以 0xFFFF=白，0x0000=黑。 */
#define LCD_COLOR_WHITE   ( 0xFFFFU )
#define LCD_COLOR_BLACK   ( 0x0000U )
#define LCD_COLOR_RED     ( 0xF800U )
#define LCD_COLOR_GREEN   ( 0x07E0U )
#define LCD_COLOR_BLUE    ( 0x001FU )
#define LCD_COLOR_YELLOW  ( 0xFFE0U )
#define LCD_COLOR_CYAN    ( 0x07FFU )

/* ── 对外函数 ───────────────────────────────────────────────────────────── */

/** @brief 初始化 FSMC + ILI9341，开背光。main() 里调一次。 */
void LCD_Init(void);

/** @brief 整屏刷成一种颜色，例如 LCD_Clear(LCD_COLOR_BLACK) */
void LCD_Clear(uint16_t color);

/** @brief 在 (x,y) 画一个点。x:0~239，y:0~319 */
void LCD_DrawPoint(uint16_t x, uint16_t y, uint16_t color);

/** @brief 填充矩形：从 (x,y) 开始，宽 w 高 h，全填 color */
void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);

/**
  * @brief 在 (x,y) 显示一个 ASCII 字符（5x7 点阵放大 2 倍 → 10x14 像素）
  * @note  字符左上角在 (x,y)；bg 是背景色，fg 是前景色。
  */
void LCD_ShowChar(uint16_t x, uint16_t y, char ch, uint16_t fg, uint16_t bg);

/**
  * @brief 在 (x,y) 显示一串 ASCII 字符串
  * @note  每个字符占 12 像素宽（10 像素字 + 2 像素间隔）。
  */
void LCD_ShowString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg);

#endif /* __BSP_LCD_H */
