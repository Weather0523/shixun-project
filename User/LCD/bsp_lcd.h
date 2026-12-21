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

/* ── 屏幕尺寸 ────────────────────────────────────────────────────────────
 * ★ 2026-12-21 17:55 改为横屏 320×240 与方向表一致：MADCTL 0x68 的 MV=1
 *   会把行列交换，实际可寻址窗口是 320 列 × 240 行；原来按竖屏 240×320
 *   画，y>239 的按键和状态栏全被裁掉（这就是"有显示但点按键没后续"）。
 *   现在界面层也按 320×240 横屏排。 */
#define LCD_WIDTH         ( 320U )
#define LCD_HEIGHT        ( 240U )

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

/* ── UI 用的扩展颜色 ─────────────────────────────────────────────────────
 *   这些是 RGB565 拼出来的：高 5 位红、中 6 位绿、低 5 位蓝。
 *   数值越大越亮。比如深蓝 0x0210 = 红0 绿1 蓝16，是很暗的蓝，做底色。 */
#define LCD_COLOR_DARK_BLUE  ( 0x0210U )   /* 标题栏深蓝底 */
#define LCD_COLOR_DARK_GRAY  ( 0x2104U )   /* 卡片底色（深灰蓝）*/
#define LCD_COLOR_GRAY       ( 0x8410U )   /* 次要文字灰 */
#define LCD_COLOR_ORANGE     ( 0xFC00U )   /* 温度强调橙 */
#define LCD_COLOR_SOFT_GREEN ( 0x3666U )   /* 湿度强调柔和绿 */

/* ── 屏幕方向表（运行时可切换，串口发 'd' 循环）─────────────────────────
 *   ★ 这个表把"显示方向(MADCTL)"和"触摸坐标变换"绑在一起，
 *     切换方向时两者同步生效，不会出现"字正了但触摸错位"。
 *   成员：
 *     madctl  — 写 0x36 寄存器的值（MY MX MV BGR）
 *     swapXY  — 触摸原始 X/Y 是否交换（MV=1 横屏时必须交换）
 *     mirrorX — 屏幕 X 方向的触摸值是否取反
 *     mirrorY — 屏幕 Y 方向的触摸值是否取反 */
typedef struct
{
    uint8_t madctl;
    uint8_t swapXY;
    uint8_t mirrorX;
    uint8_t mirrorY;
} LCD_DirCfg_t;

extern const LCD_DirCfg_t LCD_DirTable[];  /* 3 种横屏配置，定义在 bsp_lcd.c */
extern uint8_t LCD_DirIndex;               /* 当前方向序号 0~2 */
#define LCD_DIR_COUNT  ( 3U )

/** @brief 切换屏幕方向：写 MADCTL + 整屏清黑。index 超范围自动取模。 */
void LCD_SetDirection(uint8_t index);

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

/**
  * @brief 放大版字符：把 5x7 点阵的每个点放大成 scale x scale 像素
  * @param scale 放大倍数：1=原始5x7，2=10x14（默认），3=15x21，4=20x28…
  * @note  UI 里做大数字就用 scale=4，做标签用 scale=2。
  *        字符总宽 = (5+1) * scale，总高 = 7 * scale。
  */
void LCD_ShowCharScale(uint16_t x, uint16_t y, char ch, uint16_t fg, uint16_t bg, uint8_t scale);

/**
  * @brief 放大版字符串，每个字符间距 = 1 个点的宽度
  * @note  字符步进 = 6 * scale，例如 scale=2 时每个字符占 12 像素。
  */
void LCD_ShowStringScale(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg, uint8_t scale);

#endif /* __BSP_LCD_H */
