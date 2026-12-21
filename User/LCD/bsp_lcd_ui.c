#include "bsp_lcd_ui.h"
#include "bsp_lcd.h"
#include <stddef.h>        /* NULL 定义（ARMCC 不会自动包含）*/

/* ============================================================================
 * 文件：bsp_lcd_ui.c
 * 作用：智能手环仪表盘的界面布局（横屏 320×240）
 *
 * ── 设计思路 ──────────────────────────────────────────────────────────────
 *   1. 静态部分（标题栏、三张卡片边框、标签、单位）只在 LCD_UI_Init() 画一次，
 *      之后绝不重画——因为 FSMC 刷一遍整屏要写 7 万多个像素，很慢。
 *   2. 动态部分（大数字）每 500ms 刷一次，但只擦掉"数字那一小块"矩形，
 *      再写新数字，其他像素不动。这叫"局部刷新"，是 UI 的基本功。
 *   3. 所有布局坐标集中放在下面的宏里，想挪位置只改宏，不用翻代码。
 *
 * ── 横屏 320×240 布局（2026-12-21 17:55 重排）────────────────────────────
 *   ┌──────────────────────────────────────────────┐ y=0
 *   │      SMART WRISTBAND            D:0           │ 标题栏 0~34
 *   ├──────────────────────────────────────────────┤ y=42
 *   │ ┌──────┐  ┌──────┐  ┌──────┐                 │
 *   │ │ HUM  │  │ TEMP │  │ STEP │                 │ 三张卡片 42~150
 *   │ │ 52   │  │ 24   │  │ 0123 │                 │
 *   │ │ %RH  │  │  C   │  │ STEPS│                 │
 *   │ └──────┘  └──────┘  └──────┘                 │
 *   ├──────────────────────────────────────────────┤ y=158
 *   │  ┌──── LED ────┐   ┌──── BEEP ───┐            │ 触摸按键 158~202
 *   ├──────────────────────────────────────────────┤ y=208
 *   │ TP:120,180           R:000,000                │ 状态栏 212~226
 *   └──────────────────────────────────────────────┘ y=240
 *
 *   ★ 为什么重排：原来界面按竖屏 240×320 写，但屏幕方向是 0x68 横屏，
 *     实际只有 240 行可见 → y>239 的按键和状态栏落到屏外，看着"有显示
 *     但点按键没反应"。现在尺寸/界面统一成 320×240 横屏。
 * ==========================================================================*/

/* ── 布局参数（横屏：320 宽 x 240 高）─────────────────────────────────── */
#define UI_TITLE_H       ( 34U )    /* 标题栏高度 */
#define TITLE_UNDER_Y    ( 32U )    /* 标题栏下边线位置 */

#define CARD_Y           ( 42U )    /* 三张卡片顶部 */
#define CARD_W           ( 96U )    /* 卡片宽度：8+96+8+96+8+96+8 = 320 */
#define CARD_H           ( 108U )   /* 卡片高度：42~150 */
#define CARD_X_HUM       ( 8U )     /* 湿度卡片 X */
#define CARD_X_TEMP      ( 112U )   /* 温度卡片 X */
#define CARD_X_STEP      ( 216U )   /* 步数卡片 X */

#define KEY_Y            ( 158U )   /* 触摸按键顶部 */
#define KEY_H            ( 44U )    /* 触摸按键高度：158~202 */
#define KEY_W            ( 140U )   /* 触摸按键宽度 */
#define KEY1_X           ( 14U )    /* 左键 LED 的 X */
#define KEY2_X           ( 166U )   /* 右键 BEEP 的 X（14+140+12=166）*/

#define STATUS_Y         ( 208U )   /* 底部状态栏分隔线 Y */
#define STATUS_TEXT_Y    ( 212U )   /* 状态栏文字 Y（显示 TP 坐标/原始值）*/

/* 大数字显示位置和擦除区（scale=4：每字 24×28 像素）
 * 湿度/温度：2 位数 = 48 宽；卡片内居中 → 卡片 X + (96-48)/2 = X + 24 */
#define NUM_Y            ( 78U )    /* 湿度/温度数字 Y */
#define NUM2_W           ( 48U )    /* 2 位数字宽 */
#define NUM2_H           ( 28U )    /* scale=4 字高 */

/* 步数：4 位数 scale=3：每字 17 宽 → 4×17=68；卡片内居中 → 216+(96-68)/2=230 */
#define STEP_NUM_X       ( 230U )
#define STEP_NUM_Y       ( 82U )
#define STEP_NUM_W       ( 68U )
#define STEP_NUM_H       ( 21U )
#define STEP_NUM_SCALE   ( 3U )

/* 步数卡片的诊断小字（GY-521 没连上时显示原因）：数字下方、STEPS 上方 */
#define STEP_DIAG_Y      ( 105U )
#define STEP_DIAG_H      ( 14U )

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
static void LCD_UI_Draw2Num(uint16_t x, uint16_t y, uint8_t val, uint8_t valid, uint16_t color)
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

    LCD_ShowStringScale(x, y, buf, color, LCD_COLOR_DARK_GRAY, 4U);
}

/** @brief 在步数卡片写数字：mpuOk=0 显示 "--"，否则 4 位（高位补 0） */
static void LCD_UI_DrawStep(uint16_t steps, uint8_t mpuOk)
{
    char buf[5];
    uint16_t x;

    if (mpuOk == 0U)
    {
        buf[0] = '-';
        buf[1] = '-';
        buf[2] = '\0';
        x = (uint16_t)(CARD_X_STEP + ((CARD_W - (2U * 17U)) / 2U));   /* 居中 "--" */
        LCD_ShowStringScale(x, STEP_NUM_Y, buf, LCD_COLOR_GRAY, LCD_COLOR_DARK_GRAY, STEP_NUM_SCALE);
        return;
    }

    buf[0] = (char)('0' + ((steps / 1000U) % 10U));
    buf[1] = (char)('0' + ((steps / 100U)  % 10U));
    buf[2] = (char)('0' + ((steps / 10U)   % 10U));
    buf[3] = (char)('0' + (steps % 10U));
    buf[4] = '\0';

    LCD_ShowStringScale(STEP_NUM_X, STEP_NUM_Y, buf, LCD_COLOR_CYAN, LCD_COLOR_DARK_GRAY, STEP_NUM_SCALE);
}

/* 诊断缓存：只在状态变化时重画诊断区，避免每 500ms 重刷出现闪烁 */
static uint8_t s_diagLastOk   = 0xFFU;
static uint8_t s_diagLastDiag = 0xFFU;
static uint8_t s_diagLastWho  = 0xFFU;
static uint8_t s_diagLastIdle = 0xFFU;

/** @brief 在步数卡片的诊断小字区显示未连上的原因（连上时恢复 STEPS 单位）
  *   第一行（y=105）：
  *     NO ACK = I2C 没应答（没供电/SCL SDA 接反或没接/AD0 不接地地址变 0x69）
  *     ID:xx  = 有应答但 WHO_AM_I 读成 xx（00 = 线被拉低/没供电的假应答）
  *     WR ERR = 能读 ID 但写寄存器失败（接触不良）
  *   第二行（y=122，平时是 STEPS）：没连上时改显示总线空闲电平 L:xy
  *     x=SCL(PC6) y=SDA(PC7)，1=高 0=低。正常空闲应为 L:11（上拉拉高）；
  *     L:00 = 两根线都低 → 模块没供上电 / GND 没接 / 接错脚；L:10/L:01 = 某条线被拉死。
  */
static void LCD_UI_DrawStepDiag(uint8_t mpuOk, uint8_t diag, uint8_t who, uint8_t idle)
{
    char buf[8];
    const char  *text;
    uint16_t     textColor;
    uint16_t     len;
    uint16_t     x;
    static const char HEX[] = "0123456789ABCDEF";

    /* 状态没变就不重画，防闪烁 */
    if ((mpuOk == s_diagLastOk) && (diag == s_diagLastDiag) &&
        (who == s_diagLastWho) && (idle == s_diagLastIdle))
    {
        return;
    }
    s_diagLastOk   = mpuOk;
    s_diagLastDiag = diag;
    s_diagLastWho  = who;
    s_diagLastIdle = idle;

    /* ① 第一行诊断小字 */
    LCD_FillRect(CARD_X_STEP, STEP_DIAG_Y, CARD_W, STEP_DIAG_H, LCD_COLOR_DARK_GRAY);

    if (mpuOk != 0U)
    {
        text = NULL;
    }
    else if (diag == 1U)
    {
        text = "NO ACK";  textColor = LCD_COLOR_RED;    len = 6U;
    }
    else if (diag == 2U)
    {
        buf[0] = 'I'; buf[1] = 'D'; buf[2] = ':';
        buf[3] = HEX[(who >> 4) & 0x0FU];
        buf[4] = HEX[who & 0x0FU];
        buf[5] = '\0';
        text = buf;       textColor = LCD_COLOR_YELLOW; len = 5U;
    }
    else if (diag == 3U)
    {
        text = "WR ERR";  textColor = LCD_COLOR_RED;    len = 6U;
    }
    else
    {
        text = "WAIT";    textColor = LCD_COLOR_GRAY;   len = 4U;
    }

    if (text != NULL)
    {
        x = (uint16_t)(CARD_X_STEP + ((CARD_W - (len * 12U)) / 2U));
        LCD_ShowStringScale(x, STEP_DIAG_Y, text, textColor, LCD_COLOR_DARK_GRAY, 2U);
    }

    /* ② 第二行（单位区）：连上画 STEPS，没连上画空闲电平 L:xy */
    LCD_FillRect(CARD_X_STEP, 120U, CARD_W, 18U, LCD_COLOR_DARK_GRAY);
    if (mpuOk != 0U)
    {
        LCD_ShowStringScale(234U, 122U, "STEPS", LCD_COLOR_CYAN, LCD_COLOR_DARK_GRAY, 2U);
    }
    else
    {
        buf[0] = 'L';
        buf[1] = ':';
        buf[2] = (char)('0' + (((idle >> 1) & 1U) ? 1 : 0));
        buf[3] = (char)('0' + ((idle & 1U) ? 1 : 0));
        buf[4] = '\0';
        LCD_ShowStringScale(240U, 122U, buf, LCD_COLOR_GRAY, LCD_COLOR_DARK_GRAY, 2U);  /* 4 字=48px 居中 */
    }
}

/* ── 对外接口 ───────────────────────────────────────────────────────────── */

void LCD_UI_Init(void)
{
    s_diagLastOk = 0xFFU;      /* 整屏重画后诊断区缓存作废，下一帧重新画 */

    /* ① 整屏清黑，画标题栏 */
    LCD_Clear(LCD_COLOR_BLACK);
    LCD_FillRect(0U, 0U, LCD_WIDTH, UI_TITLE_H, LCD_COLOR_DARK_BLUE);
    LCD_FillRect(0U, TITLE_UNDER_Y, LCD_WIDTH, 2U, LCD_COLOR_CYAN);   /* 标题栏下边线 */
    /* "SMART WRISTBAND" 共 14 字符，scale=2 时每字符 12px → 总宽 168，左边界 (320-168)/2=76 */
    LCD_ShowStringScale(76U, 10U, "SMART WRISTBAND", LCD_COLOR_WHITE, LCD_COLOR_DARK_BLUE, 2U);

    /* ② 湿度卡片：柔和绿边框 + 标签 + 单位 */
    LCD_FillRect(CARD_X_HUM, CARD_Y, CARD_W, CARD_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_Border(CARD_X_HUM, CARD_Y, CARD_W, CARD_H, LCD_COLOR_SOFT_GREEN);
    LCD_ShowStringScale(38U, 50U, "HUM", LCD_COLOR_GRAY, LCD_COLOR_DARK_GRAY, 2U);
    LCD_ShowStringScale(38U, 122U, "%RH", LCD_COLOR_SOFT_GREEN, LCD_COLOR_DARK_GRAY, 2U);

    /* ③ 温度卡片：橙色边框 + 标签 + 单位 */
    LCD_FillRect(CARD_X_TEMP, CARD_Y, CARD_W, CARD_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_Border(CARD_X_TEMP, CARD_Y, CARD_W, CARD_H, LCD_COLOR_ORANGE);
    LCD_ShowStringScale(136U, 50U, "TEMP", LCD_COLOR_GRAY, LCD_COLOR_DARK_GRAY, 2U);
    LCD_ShowStringScale(154U, 122U, "C", LCD_COLOR_ORANGE, LCD_COLOR_DARK_GRAY, 2U);

    /* ④ 步数卡片：青色边框 + 标签 + 单位（数字由 Update 刷新）*/
    LCD_FillRect(CARD_X_STEP, CARD_Y, CARD_W, CARD_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_Border(CARD_X_STEP, CARD_Y, CARD_W, CARD_H, LCD_COLOR_CYAN);
    LCD_ShowStringScale(240U, 50U, "STEP", LCD_COLOR_GRAY, LCD_COLOR_DARK_GRAY, 2U);
    LCD_ShowStringScale(234U, 122U, "STEPS", LCD_COLOR_CYAN, LCD_COLOR_DARK_GRAY, 2U);

    /* ⑤ 两个触摸按键：画常态 */
    LCD_UI_DrawKey(LCD_UI_KEY_LED,  0U);
    LCD_UI_DrawKey(LCD_UI_KEY_BEEP, 0U);

    /* ⑥ 底部状态栏：分隔线 + 诊断提示（具体数值等触摸时再填）*/
    LCD_FillRect(0U, STATUS_Y, LCD_WIDTH, 2U, LCD_COLOR_DARK_BLUE);
    LCD_ShowStringScale(4U, STATUS_TEXT_Y, "TP:---,---", LCD_COLOR_GRAY, LCD_COLOR_BLACK, 2U);
    LCD_ShowStringScale(200U, STATUS_TEXT_Y, "R:---,---", LCD_COLOR_GRAY, LCD_COLOR_BLACK, 2U);
}

void LCD_UI_Update(uint8_t hum, uint8_t temp, uint8_t valid,
                   uint16_t steps, uint8_t mpuOk, uint8_t diag, uint8_t who,
                   uint8_t idle)
{
    /* 只擦数字那一小块，其他静态内容不动——局部刷新，快且无闪烁 */
    LCD_FillRect(32U, NUM_Y, NUM2_W, NUM2_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_Draw2Num(32U, NUM_Y, hum, valid, LCD_COLOR_SOFT_GREEN);

    LCD_FillRect(136U, NUM_Y, NUM2_W, NUM2_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_Draw2Num(136U, NUM_Y, temp, valid, LCD_COLOR_ORANGE);

    LCD_FillRect(STEP_NUM_X, STEP_NUM_Y, STEP_NUM_W, STEP_NUM_H, LCD_COLOR_DARK_GRAY);
    LCD_UI_DrawStep(steps, mpuOk);
    LCD_UI_DrawStepDiag(mpuOk, diag, who, idle);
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

    /* ① 状态栏左半：映射后的屏幕坐标 "TP:120,180"（10 字符=120px）*/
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

    /* ② 状态栏右半：原始 ADC 值右移 4 位压成 0~255，方便看"摸的时候有没有跳" */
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
    LCD_FillRect(200U, STATUS_TEXT_Y, 112U, 16U, LCD_COLOR_BLACK);
    LCD_ShowStringScale(200U, STATUS_TEXT_Y, buf, color, LCD_COLOR_BLACK, 2U);
}

void LCD_UI_ShowDir(uint8_t dir)
{
    char buf[4];

    /* 方向号放在标题栏右上角（3 字符 scale=2 = 36px → 280~316）*/
    buf[0] = 'D';
    buf[1] = ':';
    buf[2] = (char)('0' + (dir % 10U));
    buf[3] = '\0';

    LCD_ShowStringScale(280U, 10U, buf, LCD_COLOR_YELLOW, LCD_COLOR_DARK_BLUE, 2U);
}

uint8_t LCD_UI_HitTest(uint16_t x, uint16_t y)
{
    /* 判断触点是否落在某个按键矩形内 */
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
    uint16_t textW;

    /* 按键按下时反色高亮：底色变亮、文字变深，松手恢复 */
    if (key == LCD_UI_KEY_LED)
    {
        x = KEY1_X;
        label = "LED";
        textW = 3U * 12U;                     /* 3 字符 × 12px */
        boxColor  = LCD_COLOR_SOFT_GREEN;
        fillColor = (pressed != 0U) ? LCD_COLOR_SOFT_GREEN : LCD_COLOR_DARK_GRAY;
    }
    else
    {
        x = KEY2_X;
        label = "BEEP";
        textW = 4U * 12U;                     /* 4 字符 × 12px */
        boxColor  = LCD_COLOR_ORANGE;
        fillColor = (pressed != 0U) ? LCD_COLOR_ORANGE : LCD_COLOR_DARK_GRAY;
    }
    textColor = (pressed != 0U) ? LCD_COLOR_BLACK : boxColor;

    /* 只重画这一个按键的小矩形，其他区域不动 */
    LCD_FillRect(x, KEY_Y, KEY_W, KEY_H, fillColor);
    LCD_UI_Border(x, KEY_Y, KEY_W, KEY_H, boxColor);

    /* 文字居中：按键宽 140，scale=2 字高 14 */
    {
        uint16_t tx = (uint16_t)(x + (KEY_W - textW) / 2U);
        uint16_t ty = (uint16_t)(KEY_Y + (KEY_H - 14U) / 2U);
        LCD_ShowStringScale(tx, ty, label, textColor, fillColor, 2U);
    }
}
