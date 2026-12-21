#include "bsp_lcd_ui.h"
#include "bsp_lcd.h"

/* ============================================================================
 * 文件：bsp_lcd_ui.c
 * 作用：温湿度仪表盘的界面布局
 *
 * ── 设计思路 ──────────────────────────────────────────────────────────────
 *   1. 静态部分（标题栏、卡片边框、标签、单位）只在 LCD_UI_Init() 画一次，
 *      之后绝不重画——因为 FSMC 刷一遍整屏要写 7 万多个像素，很慢。
 *   2. 动态部分（大数字）每 500ms 刷一次，但只擦掉"数字那一小块"矩形，
 *      再写新数字，其他像素不动。这叫"局部刷新"，是 UI 的基本功。
 *   3. 所有布局坐标集中放在下面的宏里，想挪位置只改宏，不用翻代码。
 * ==========================================================================*/

/* ── 布局参数（单位：像素；屏幕 240 宽 x 320 高）─────────────────────────
 *   竖屏 240x320 从上到下排布：
 *     标题栏 0~42 / 湿度卡 50~150 / 温度卡 156~256 / 按键 262~306 / 状态栏 310~320
 *   ★ 加了两个触摸按键后，卡片和状态栏都压缩了，坐标都是这里集中定义。 */
#define UI_TITLE_H       ( 42U )    /* 标题栏高度 */
#define CARD_X           ( 14U )    /* 卡片左边距 */
#define CARD_W           ( 212U )   /* 卡片宽度（14 + 212 + 14 = 240）*/
#define CARD_H           ( 96U )    /* 卡片高度（原 104，压缩给按键腾地方）*/

#define HUM_CARD_Y       ( 50U )    /* 湿度卡片顶部：50~146 */
#define TEMP_CARD_Y      ( 152U )   /* 温度卡片顶部：152~248 */

/* 两个触摸按键：并排放在卡片下方 */
#define KEY_Y            ( 256U )   /* 按键顶部 */
#define KEY_H            ( 46U )    /* 按键高度 */
#define KEY_W            ( 100U )   /* 按键宽度 */
#define KEY1_X           ( 14U )    /* 左键 LED 的 X */
#define KEY2_X           ( 126U )   /* 右键 BEEP 的 X（14+100+12=126）*/

#define STATUS_Y         ( 306U )   /* 底部状态栏分隔线 Y */
#define STATUS_TEXT_Y    ( 308U )   /* 状态栏文字 Y（在这行显示 TP 坐标）*/

/* 大数字的显示位置和擦除区（scale=5：字宽 5*5=25，高 7*5=35）*/
#define NUM_X            ( 30U )    /* 数字起始 X */
#define NUM_W            ( 76U )    /* 擦除宽度：2 位数 60px + 余量 */
#define NUM_H            ( 38U )    /* 擦除高度：字高 35px + 余量 */
#define NUM_Y_HUM        ( 82U )    /* 湿度数字 Y（卡片 50~146 内）*/
#define NUM_Y_TEMP       ( 184U )   /* 温度数字 Y（卡片 152~248 内）*/

/* ── 内部小工具 ─────────────────────────────────────────────────────────── */

/** @brief 画一个空心矩形边框（4 条 2px 粗的线） */
static void LCD_UI_Border(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    LCD_FillRect(x, y, w, 2U, color);                            /* 上边 */
    LCD_FillRect(x, (uint16_t)(y + h - 2U), w, 2U, color);       /* 下边 */
    LCD_FillRect(x, y, 2U, h, color);                            /* 左边 */
    LCD_FillRect((uint16_t)(x + w - 2U), y, 2U, h, color);       /* 右边 */
}

/** @brief 在指定位置写 2 位数字；valid=0 时写 "--"（数据还没读到） */
static void LCD_UI_DrawNum(uint16_t x, uint16_t y, uint8_t val, uint8_t valid, uint16_t color)
{
    char buf[3];

    if (valid != 0U)
    {
        buf[0] = (char)('0' + (val / 10U));   /* 十位 */
        buf[1] = (char)('0' + (val % 10U));   /* 个位 */
    }
    else
    {
        buf[0] = '-';
        buf[1] = '-';
    }
    buf[2] = '\0';

    /* scale=5：5x7 点阵放大成 25x35 像素，做仪表盘大数字 */
    LCD_ShowStringScale(x, y, buf, color, LCD_COLOR_DARK_GRAY, 5U);
}

/* ── 对外接口 ───────────────────────────────────────────────────────────── */

void LCD_UI_Init(void)
{
    /* ① 整屏清黑，画标题栏 */
    LCD_Clear(LCD_COLOR_BLACK);
    LCD_FillRect(0U, 0U, LCD_WIDTH, UI_TITLE_H, LCD_COLOR_DARK_BLUE);
    LCD_FillRect(0U, UI_TITLE_H - 2U, LCD_WIDTH, 2U, LCD_COLOR_CYAN);  /* 标题栏下边线 */
    /* "ENV MONITOR" 共 11 字符，scale=3 时每字符 18px → 总宽 198，左边界 (240-198)/2=21 */
    LCD_ShowStringScale(21U, 12U, "ENV MONITOR", LCD_COLOR_WHITE, LCD_COLOR_DARK_BLUE, 3U);

    /* ② 湿度卡片：柔和绿边框 + 标签 + 单位 */
    LCD_FillRect(CARD_X, HUM_CARD_Y, CARD_W, CARD_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_Border(CARD_X, HUM_CARD_Y, CARD_W, CARD_H, LCD_COLOR_SOFT_GREEN);
    LCD_ShowStringScale(22U, 58U, "HUMIDITY", LCD_COLOR_GRAY, LCD_COLOR_DARK_GRAY, 2U);
    LCD_ShowStringScale(112U, 100U, "%RH", LCD_COLOR_SOFT_GREEN, LCD_COLOR_DARK_GRAY, 2U);

    /* ③ 温度卡片：橙色边框 + 标签 + 单位 */
    LCD_FillRect(CARD_X, TEMP_CARD_Y, CARD_W, CARD_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_Border(CARD_X, TEMP_CARD_Y, CARD_W, CARD_H, LCD_COLOR_ORANGE);
    LCD_ShowStringScale(22U, 160U, "TEMPERATURE", LCD_COLOR_GRAY, LCD_COLOR_DARK_GRAY, 2U);
    LCD_ShowStringScale(112U, 202U, "C", LCD_COLOR_ORANGE, LCD_COLOR_DARK_GRAY, 3U);

    /* ④ 两个触摸按键：画常态 */
    LCD_UI_DrawKey(LCD_UI_KEY_LED,  0U);
    LCD_UI_DrawKey(LCD_UI_KEY_BEEP, 0U);

    /* ⑤ 底部状态栏：分隔线 + 诊断提示（具体数值等触摸时再填）*/
    LCD_FillRect(0U, STATUS_Y, LCD_WIDTH, 2U, LCD_COLOR_DARK_BLUE);
    LCD_ShowStringScale(4U, STATUS_TEXT_Y, "TP:---,---", LCD_COLOR_GRAY, LCD_COLOR_BLACK, 2U);
    LCD_ShowStringScale(126U, STATUS_TEXT_Y, "R:---,---", LCD_COLOR_GRAY, LCD_COLOR_BLACK, 2U);
}

void LCD_UI_Update(uint8_t hum, uint8_t temp, uint8_t valid)
{
    /* 只擦数字那一小块，其他静态内容不动——局部刷新，快且无闪烁 */
    LCD_FillRect(NUM_X, NUM_Y_HUM, NUM_W, NUM_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_DrawNum(NUM_X, NUM_Y_HUM, hum, valid, LCD_COLOR_SOFT_GREEN);

    LCD_FillRect(NUM_X, NUM_Y_TEMP, NUM_W, NUM_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_DrawNum(NUM_X, NUM_Y_TEMP, temp, valid, LCD_COLOR_ORANGE);
}

void LCD_UI_ShowTouch(uint16_t x, uint16_t y, uint8_t irq,
                      uint16_t rawX, uint16_t rawY)
{
    char buf[12];
    uint16_t rX;
    uint16_t rY;
    uint16_t color;

    /* 诊断颜色：绿 = PENIRQ 低电平确认按下；红 = 靠坐标兜底判出来的 */
    color = (irq == 0U) ? LCD_COLOR_GREEN : LCD_COLOR_RED;

    /* ① 状态栏左半：映射后的屏幕坐标 "TP:120,180" */
    buf[0]  = 'T';
    buf[1]  = 'P';
    buf[2]  = ':';
    buf[3]  = (char)('0' + ((x / 100U) % 10U));
    buf[4]  = (char)('0' + ((x / 10U)  % 10U));
    buf[5]  = (char)('0' + (x % 10U));
    buf[6]  = ',';
    buf[7]  = (char)('0' + ((y / 100U) % 10U));
    buf[8]  = (char)('0' + ((y / 10U)  % 10U));
    buf[9]  = (char)('0' + (y % 10U));
    buf[10] = '\0';
    LCD_FillRect(4U, STATUS_TEXT_Y, 120U, 16U, LCD_COLOR_BLACK);
    LCD_ShowStringScale(4U, STATUS_TEXT_Y, buf, LCD_COLOR_CYAN, LCD_COLOR_BLACK, 2U);

    /* ③ 状态栏右半：原始 ADC 值右移 4 位压成 0~255，方便看"摸的时候有没有跳" */
    rX = (uint16_t)(rawX >> 4);
    rY = (uint16_t)(rawY >> 4);
    buf[0] = 'R';
    buf[1] = ':';
    buf[2] = (char)('0' + ((rX / 100U) % 10U));
    buf[3] = (char)('0' + ((rX / 10U)  % 10U));
    buf[4] = (char)('0' + (rX % 10U));
    buf[5] = ',';
    buf[6] = (char)('0' + ((rY / 100U) % 10U));
    buf[7] = (char)('0' + ((rY / 10U)  % 10U));
    buf[8] = (char)('0' + (rY % 10U));
    buf[9] = '\0';
    LCD_FillRect(126U, STATUS_TEXT_Y, 110U, 16U, LCD_COLOR_BLACK);
    LCD_ShowStringScale(126U, STATUS_TEXT_Y, buf, color, LCD_COLOR_BLACK, 2U);
}

void LCD_UI_ShowDir(uint8_t dir)
{
    char buf[4];

    /* 方向号挪到标题栏右上角（原来在状态栏，和 TP 坐标抢位置）*/
    buf[0] = 'D';
    buf[1] = ':';
    buf[2] = (char)('0' + (dir % 10U));
    buf[3] = '\0';

    LCD_ShowStringScale(200U, 12U, buf, LCD_COLOR_YELLOW, LCD_COLOR_DARK_BLUE, 2U);
}

uint8_t LCD_UI_HitTest(uint16_t x, uint16_t y)
{
    /* 判断触点是否落在某个按键矩形内（含边框，稍微放宽 2px 容错）*/
    if ((y >= KEY_Y) && (y <= (KEY_Y + KEY_H)))
    {
        if ((x >= KEY1_X) && (x <= (KEY1_X + KEY_W)))
        {
            return LCD_UI_KEY_LED;
        }
        if ((x >= KEY2_X) && (x <= (KEY2_X + KEY_W)))
        {
            return LCD_UI_KEY_BEEP;
        }
    }
    return LCD_UI_KEY_NONE;
}

void LCD_UI_DrawKey(uint8_t key, uint8_t pressed)
{
    uint16_t x;
    uint16_t boxColor;
    uint16_t textColor;
    uint16_t fillColor;
    const char *label;

    /* 按键按下时反色高亮：底色变亮、文字变深，松手恢复 */
    if (key == LCD_UI_KEY_LED)
    {
        x = KEY1_X;
        label = "LED";
        boxColor  = LCD_COLOR_SOFT_GREEN;
        fillColor = (pressed != 0U) ? LCD_COLOR_SOFT_GREEN : LCD_COLOR_DARK_GRAY;
    }
    else
    {
        x = KEY2_X;
        label = "BEEP";
        boxColor  = LCD_COLOR_ORANGE;
        fillColor = (pressed != 0U) ? LCD_COLOR_ORANGE : LCD_COLOR_DARK_GRAY;
    }
    textColor = (pressed != 0U) ? LCD_COLOR_BLACK : boxColor;

    /* 只重画这一个按键的小矩形，其他区域不动 */
    LCD_FillRect(x, KEY_Y, KEY_W, KEY_H, fillColor);
    LCD_UI_Border(x, KEY_Y, KEY_W, KEY_H, boxColor);

    /* 文字居中：按键宽 100，scale=2 时每字符 12 像素 */
    {
        uint16_t textW = (uint16_t)((label[0] == 'L') ? 3U : 4U) * 12U;
        uint16_t tx = (uint16_t)(x + (KEY_W - textW) / 2U);
        uint16_t ty = (uint16_t)(KEY_Y + (KEY_H - 14U) / 2U);
        LCD_ShowStringScale(tx, ty, label, textColor, fillColor, 2U);
    }
}
