#ifndef __BSP_LCD_UI_H
#define __BSP_LCD_UI_H

/* ============================================================================
 * 文件：bsp_lcd_ui.h
 * 作用：温湿度仪表盘的界面布局（画什么、画在哪）
 *
 * ── 和 bsp_lcd.h 的分工 ──────────────────────────────────────────────────
 *   bsp_lcd.c  = 底层驱动，只管"怎么画一个点/一个字符"
 *   bsp_lcd_ui.c = 界面层，只管"界面长什么样、文字放哪个坐标"
 *   分开的好处：以后想改布局，只动 ui 文件，不碰驱动。
 *
 * ── 屏幕布局（240 宽 x 320 高，竖着拿）─────────────────────────────────
 *   ┌────────────────────────────┐  y=0
 *   │      ENV MONITOR           │  标题栏（深蓝底）
 *   ├────────────────────────────┤  y=44
 *   │  ┌──────────────────────┐  │  湿度卡片
 *   │  │ HUMIDITY             │  │
 *   │  │   52  %RH            │  │  大数字
 *   │  └──────────────────────┘  │
 *   │  ┌──────────────────────┐  │  温度卡片
 *   │  │ TEMPERATURE          │  │
 *   │  │   24  C              │  │
 *   │  └──────────────────────┘  │
 *   ├────────────────────────────┤  y=280
 *   │ TP:120,180      TOUCH:OK   │  底部状态栏
 *   └────────────────────────────┘  y=320
 * ==========================================================================*/

#include "stm32f10x.h"

/** @brief 画一次静态框架：标题栏、两张卡片的边框和标签、单位符号。
  * @note  只在 LCD_Init() 之后调用一次，之后不要重复画（费时间）。 */
void LCD_UI_Init(void);

/** @brief 刷新湿度/温度/步数的大数字（只擦掉数字那一小块，不重画整屏）
  * @param hum   湿度整数值，例如 52
  * @param temp  温度整数值，例如 24
  * @param valid 0=数据还没读到（显示 "--"），非0=正常显示数字
  * @param steps 累计步数（0~65535），显示 4 位高位补 0
  * @param mpuOk 0=GY-521 没初始化成功（步数显示 "--"），非0=正常显示
  * @param diag  未连上时的诊断码（MPU_DIAG_xxx）：显示 NO ACK / ID:xx / WR ERR
  * @param who   未连上时读到的 WHO_AM_I 原始值（diagnose 用）
  * @param idle  初始化前总线空闲电平：bit1=SCL bit0=SDA（1=高），显示为 L:xy
  */
void LCD_UI_Update(uint8_t hum, uint8_t temp, uint8_t valid,
                   uint16_t steps, uint8_t mpuOk, uint8_t diag, uint8_t who,
                   uint8_t idle);

/** @brief 刷新底部触摸诊断信息：屏坐标 + PENIRQ 电平 + 原始 ADC 值
  * @param x 映射后的屏幕坐标 X
  * @param y 映射后的屏幕坐标 Y
  * @param irq   PENIRQ 电平（0=按下，1=松开）
  * @param rawX  未变换的原始 ADC X（0~4095）
  * @param rawY  未变换的原始 ADC Y（0~4095）
  * @note  状态栏文字颜色：绿=IRQ 确认按下，红=坐标兜底判断按下。
  *        （触点十字光标已按要求去掉，只保留状态栏诊断数值。）
  */
void LCD_UI_ShowTouch(uint16_t x, uint16_t y, uint8_t irq,
                      uint16_t rawX, uint16_t rawY);

/** @brief 在状态栏最右侧显示当前方向号 D:n（n=0~3）
  * @note  串口发 'd' 切换方向、重画框架后调用，方便看出当前是哪一种方向。
  */
void LCD_UI_ShowDir(uint8_t dir);

/* ── 两个触摸虚拟按键 ─────────────────────────────────────────────────────
 *   左键 KEY1：翻转 RGB 灯亮灭（等价于物理 K1）
 *   右键 KEY2：翻转蜂鸣器响停（等价于物理 K2）
 *   坐标判断和画法都放 UI 层，任务层只问"点中哪个键"。 */
#define LCD_UI_KEY_NONE   ( 0U )
#define LCD_UI_KEY_LED    ( 1U )
#define LCD_UI_KEY_BEEP   ( 2U )

/** @brief 判断触点落在哪个虚拟按键上
  * @retval LCD_UI_KEY_LED / KEY_BEEP / KEY_NONE（没点中）
  */
uint8_t LCD_UI_HitTest(uint16_t x, uint16_t y);

/** @brief 重画某个按键；pressed=1 画按下高亮，0 画常态
  * @note  只擦这个按键那一小块，按下有视觉反馈，松开恢复。
  */
void LCD_UI_DrawKey(uint8_t key, uint8_t pressed);

#endif /* __BSP_LCD_UI_H */
