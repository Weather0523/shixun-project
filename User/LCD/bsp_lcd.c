#include "bsp_lcd.h"
#include "bsp_lcd_font.h"
#include "bsp_delay.h"     /* Delay_ms：复位和初始化时序要用 */
#include <stddef.h>        /* NULL 定义（ARMCC 不会自动包含，必须显式引入）*/

/* ── 方向表：显示方向(MADCTL) 和触摸坐标变换绑定在一起 ───────────────────
 *   串口发 'd' 循环切换这 4 种，底部状态栏会显示当前序号 DIR:n。
 *   顺序：0=竖屏 → 1=横屏0x28 → 2=横屏0x68(默认) → 3=横屏0xE8
 *   ★ 横屏这几种，字正不正看 madctl，触摸准不准看 swapXY/mirrorX/mirrorY。
 *     如果某个方向字正但触摸左右反，把那一项的 mirrorX 或 mirrorY 翻过来。 */
const LCD_DirCfg_t LCD_DirTable[LCD_DIR_COUNT] =
{
    /* madctl  swapXY  mirrorX  mirrorY */
    {  0x08U,   0U,     0U,      0U  },  /* 0: 竖屏 0° */
    {  0x28U,   1U,     0U,      0U  },  /* 1: 横屏（MX=0，字会镜像）*/
    {  0x68U,   1U,     0U,      1U  },  /* 2: 横屏正常（默认，野火官方值）*/
    {  0xE8U,   1U,     1U,      1U  },  /* 3: 横屏另一方向 */
};
uint8_t LCD_DirIndex = 2U;   /* 默认方向 2 = 0x68 横屏正常 */

/* ============================================================================
 * 文件：bsp_lcd.c
 * 作用：驱动 ILI9341 屏：配置 FSMC → 发初始化命令 → 画点/填充/显示字符
 *
 * ── 整体思路（三步）──────────────────────────────────────────────────────
 *   ① 配 FSMC：让 STM32 把这块屏当成"外部 SRAM"，往固定地址写数就是画点。
 *   ② 发初始化命令：ILI9341 上电是"睡着"的，要按手册发一串命令唤醒、
 *      设置颜色格式、打开显示。这一串是芯片厂商规定好的，照抄即可。
 *   ③ 应用层函数：画点 → 填充矩形 → 显示字符 → 显示字符串，一层层搭上去。
 * ==========================================================================*/

/* ── 底层：往 LCD 写一个命令 / 写一个数据 ────────────────────────────────
 * 原理：RS(A16) 这根线决定屏幕把收到的数据当"命令"还是"像素数据"。
 *       往 CMD 地址写 → A16=0 → 命令；往 DATA 地址写 → A16=1 → 数据。
 *       我们不用手动拉 IO，FSMC 会根据你写的地址自动产生对应电平。 */
static void LCD_WR_REG(uint16_t reg)
{
    LCD_CMD_ADDR = reg;
}

static void LCD_WR_DATA(uint16_t data)
{
    LCD_DATA_ADDR = data;
}

/**
  * @brief 配置 FSMC 和用到的 GPIO
  * @note  FSMC 只需配置一次。关键是把 PD/PE 上相关引脚设成"复用推挽"
  *        （交给 FSMC 外设控制），背光 PD12 和复位 PE1 是普通输出。
  */
static void LCD_FSMC_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    FSMC_NORSRAMInitTypeDef FSMC_InitStructure;
    FSMC_NORSRAMTimingInitTypeDef readTiming;
    FSMC_NORSRAMTimingInitTypeDef writeTiming;

    /* ① 开时钟：FSMC 挂在 AHB，GPIOD/GPIOE 挂在 APB2 */
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_FSMC, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOE |
                           RCC_APB2Periph_AFIO, ENABLE);

    /* ② 背光 PD12：普通推挽输出，先拉高（灭），初始化完再拉低点亮。
     *    ★ 极性说明：野火指南者配套的 3.2 寸电阻屏，背光 LED 是"低电平点亮"
     *    （LCD-BK 接 GND 就亮）。所以：拉低=亮，拉高=灭。
     *    如果之前写反（拉高开背光），现象就是"上电亮一下、初始化完就灭"。
     *    若你换的屏幕模块自带三极管、是高电平亮，只需把本函数和 LCD_Init()
     *    里控制 PD12 的两处电平对调即可。 */
    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_12;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOD, &GPIO_InitStructure);
    GPIO_SetBits(GPIOD, GPIO_Pin_12);   /* 先拉高 = 灭 */

    /* ③ 复位 PE1：普通推挽输出 */
    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_1;
    GPIO_Init(GPIOE, &GPIO_InitStructure);

    /* ④ FSMC 的复用引脚：控制线 + 数据线
     *    控制线：PD4=RD  PD5=WR  PD7=CS  PD11=RS(A16)  ★PD11 千万别漏
     *    数据线低两位：PD14=D0  PD15=D1  PD0=D2  PD1=D3
     *    数据线高几位：PD8~PD10 = D13~D15
     *    ★ PD11 就是区分"命令/数据"的 RS 线。漏配它，FSMC 的 A16
     *      信号到不了屏幕，屏会分不清命令和数据，表现为白屏/无显示。 */
    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_0  | GPIO_Pin_1  | GPIO_Pin_4  |
                                    GPIO_Pin_5  | GPIO_Pin_7  | GPIO_Pin_8  |
                                    GPIO_Pin_9  | GPIO_Pin_10 | GPIO_Pin_11 |
                                    GPIO_Pin_14 | GPIO_Pin_15;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;   /* 复用推挽：交给 FSMC */
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOD, &GPIO_InitStructure);

    /* ⑤ 数据线中间几位：PE7~PE15 = D4~D12 */
    GPIO_InitStructure.GPIO_Pin = GPIO_Pin_7  | GPIO_Pin_8  | GPIO_Pin_9  |
                                  GPIO_Pin_10 | GPIO_Pin_11 | GPIO_Pin_12 |
                                  GPIO_Pin_13 | GPIO_Pin_14 | GPIO_Pin_15;
    GPIO_Init(GPIOE, &GPIO_InitStructure);

    /* ⑥ FSMC 时序：设成 Mode A + SRAM 类型。
     *    AddressSetupTime/DataSetupTime 是插入的等待周期数，数字越大越慢越稳。
     *    这里用野火验证过的值：读 0x0F、写 0x03，72MHz 下稳定。 */
    readTiming.FSMC_AddressSetupTime      = 0x01;
    readTiming.FSMC_AddressHoldTime       = 0x00;
    readTiming.FSMC_DataSetupTime         = 0x0F;
    readTiming.FSMC_BusTurnAroundDuration = 0x00;
    readTiming.FSMC_CLKDivision           = 0x00;
    readTiming.FSMC_DataLatency           = 0x00;
    readTiming.FSMC_AccessMode            = FSMC_AccessMode_A;

    writeTiming.FSMC_AddressSetupTime      = 0x00;
    writeTiming.FSMC_AddressHoldTime       = 0x00;
    writeTiming.FSMC_DataSetupTime         = 0x03;
    writeTiming.FSMC_BusTurnAroundDuration = 0x00;
    writeTiming.FSMC_CLKDivision           = 0x00;
    writeTiming.FSMC_DataLatency           = 0x00;
    writeTiming.FSMC_AccessMode            = FSMC_AccessMode_A;

    FSMC_InitStructure.FSMC_Bank                 = FSMC_Bank1_NORSRAM1;  /* NE1 */
    FSMC_InitStructure.FSMC_DataAddressMux       = FSMC_DataAddressMux_Disable;
    FSMC_InitStructure.FSMC_MemoryType           = FSMC_MemoryType_SRAM;
    FSMC_InitStructure.FSMC_MemoryDataWidth      = FSMC_MemoryDataWidth_16b;  /* ★16位 */
    FSMC_InitStructure.FSMC_BurstAccessMode      = FSMC_BurstAccessMode_Disable;
    FSMC_InitStructure.FSMC_WaitSignalPolarity   = FSMC_WaitSignalPolarity_Low;
    FSMC_InitStructure.FSMC_WrapMode             = FSMC_WrapMode_Disable;
    FSMC_InitStructure.FSMC_WaitSignalActive     = FSMC_WaitSignalActive_BeforeWaitState;
    FSMC_InitStructure.FSMC_WriteOperation       = FSMC_WriteOperation_Enable;
    FSMC_InitStructure.FSMC_WaitSignal           = FSMC_WaitSignal_Disable;
    FSMC_InitStructure.FSMC_ExtendedMode         = FSMC_ExtendedMode_Enable;  /* 读写时序分开 */
    FSMC_InitStructure.FSMC_WriteBurst           = FSMC_WriteBurst_Disable;
    FSMC_InitStructure.FSMC_ReadWriteTimingStruct = &readTiming;
    FSMC_InitStructure.FSMC_WriteTimingStruct    = &writeTiming;

    FSMC_NORSRAMInit(&FSMC_InitStructure);
    FSMC_NORSRAMCmd(FSMC_Bank1_NORSRAM1, ENABLE);
}

/**
  * @brief 发一串命令唤醒 ILI9341 并设置显示参数
  * @note  这一串是 ILI9341 数据手册规定的"开机配方"，照抄即可，不必逐条理解。
  *        作用依次是：电源设置 → 伽马校正（调色彩）→ 像素格式 16bit →
  *        退出睡眠(0x11) → 打开显示(0x29)。
  */
static void LCD_ILI9341_Init(void)
{
    /* 硬件复位：拉低至少 10ms，再拉高等 120ms */
    GPIO_ResetBits(GPIOE, GPIO_Pin_1);
    Delay_ms(20);
    GPIO_SetBits(GPIOE, GPIO_Pin_1);
    Delay_ms(120);

    /* ── 以下寄存器配置照抄 ILI9341 官方初始化表 ── */
    LCD_WR_REG(0xCF);
    LCD_WR_DATA(0x00); LCD_WR_DATA(0xD9); LCD_WR_DATA(0x30);

    LCD_WR_REG(0xED);
    LCD_WR_DATA(0x64); LCD_WR_DATA(0x03); LCD_WR_DATA(0x12); LCD_WR_DATA(0x81);

    LCD_WR_REG(0xE8);
    LCD_WR_DATA(0x85); LCD_WR_DATA(0x10); LCD_WR_DATA(0x7A);

    LCD_WR_REG(0xCB);
    LCD_WR_DATA(0x39); LCD_WR_DATA(0x2C); LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x34); LCD_WR_DATA(0x02);

    LCD_WR_REG(0xF7);
    LCD_WR_DATA(0x20);

    LCD_WR_REG(0xEA);
    LCD_WR_DATA(0x00); LCD_WR_DATA(0x00);

    LCD_WR_REG(0xC0);              /* 电源控制 1 */
    LCD_WR_DATA(0x1B);             /* VRH[5:0] */

    LCD_WR_REG(0xC1);              /* 电源控制 2 */
    LCD_WR_DATA(0x12);             /* SAP[2:0]; BT[3:0] */

    LCD_WR_REG(0xC5);              /* VCM 控制 */
    LCD_WR_DATA(0x26); LCD_WR_DATA(0x3F);

    LCD_WR_REG(0xC7);              /* VCM 控制 2 */
    LCD_WR_DATA(0xB7);

    LCD_WR_REG(0x36);              /* 存储器访问控制：横竖屏/行列顺序 */
    /* ★ 方向值不写死，从文件顶部的方向表按 LCD_DirIndex 取（默认 2=0x68 横屏正常）。
     *   运行时串口发 'd' 可循环切换 4 种方向，触摸坐标变换跟着同一张表同步。
     *   方向速查：0x08 竖屏 / 0x28 横屏镜像 / 0x68 横屏正常 / 0xE8 横屏另一向。
     *   2026-12-21 修"整体镜像"：原来写死 0x28（MX=0，字反）→ 改用 0x68（MX=1，正常）。 */
    LCD_WR_DATA(LCD_DirTable[LCD_DirIndex].madctl);

    LCD_WR_REG(0x3A);              /* 像素格式 */
    LCD_WR_DATA(0x55);             /* ★16 位/像素（RGB565），必须和 RGB565 颜色对应 */

    LCD_WR_REG(0xB1);
    LCD_WR_DATA(0x00); LCD_WR_DATA(0x1A);

    LCD_WR_REG(0xB6);              /* 显示功能控制 */
    LCD_WR_DATA(0x0A); LCD_WR_DATA(0xA2);

    LCD_WR_REG(0xF2);              /* 3Gamma 功能关 */
    LCD_WR_DATA(0x00);

    LCD_WR_REG(0x26);              /* Gamma 曲线选择 */
    LCD_WR_DATA(0x01);

    /* 正伽马校正 */
    LCD_WR_REG(0xE0);
    LCD_WR_DATA(0x0F); LCD_WR_DATA(0x2A); LCD_WR_DATA(0x28); LCD_WR_DATA(0x08);
    LCD_WR_DATA(0x0E); LCD_WR_DATA(0x08); LCD_WR_DATA(0x54); LCD_WR_DATA(0xA9);
    LCD_WR_DATA(0x43); LCD_WR_DATA(0x0A); LCD_WR_DATA(0x0F); LCD_WR_DATA(0x00);
    LCD_WR_DATA(0x2F); LCD_WR_DATA(0x10); LCD_WR_DATA(0x0B); LCD_WR_DATA(0x0F);
    LCD_WR_DATA(0x0D); LCD_WR_DATA(0x0E);

    /* 负伽马校正 */
    LCD_WR_REG(0xE1);
    LCD_WR_DATA(0x00); LCD_WR_DATA(0x15); LCD_WR_DATA(0x17); LCD_WR_DATA(0x07);
    LCD_WR_DATA(0x11); LCD_WR_DATA(0x06); LCD_WR_DATA(0x2B); LCD_WR_DATA(0x56);
    LCD_WR_DATA(0x3C); LCD_WR_DATA(0x05); LCD_WR_DATA(0x10); LCD_WR_DATA(0x0F);
    LCD_WR_DATA(0x3F); LCD_WR_DATA(0x3F); LCD_WR_DATA(0x0F); LCD_WR_DATA(0x10);
    LCD_WR_DATA(0x12); LCD_WR_DATA(0x1B);

    LCD_WR_REG(0x11);              /* 退出睡眠 Sleep Out */
    Delay_ms(120);

    LCD_WR_REG(0x29);              /* 打开显示 Display On */
}

/**
  * @brief 设置接下来要写的像素区域（列地址 + 行地址范围）
  * @note  ILI9341 不是给个坐标就画点，而是先"圈定一个矩形窗口"，
  *        然后连续往 GRAM 写数据，屏幕按 0x2C 命令把数据依次填进窗口。
  */
static void LCD_SetWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    LCD_WR_REG(0x2A);              /* 列地址设置（X 方向）*/
    LCD_WR_DATA(x0 >> 8); LCD_WR_DATA(x0 & 0xFF);
    LCD_WR_DATA(x1 >> 8); LCD_WR_DATA(x1 & 0xFF);

    LCD_WR_REG(0x2B);              /* 行地址设置（Y 方向）*/
    LCD_WR_DATA(y0 >> 8); LCD_WR_DATA(y0 & 0xFF);
    LCD_WR_DATA(y1 >> 8); LCD_WR_DATA(y1 & 0xFF);
}

/* ============ 对外函数 ============ */

void LCD_Init(void)
{
    LCD_FSMC_Init();        /* ① 配硬件总线 */
    LCD_ILI9341_Init();     /* ② 唤醒屏幕 */
    LCD_Clear(LCD_COLOR_BLACK);  /* ③ 先刷黑屏 */
    GPIO_ResetBits(GPIOD, GPIO_Pin_12); /* ④ 开背光：低电平点亮（见 LCD_FSMC_Init 极性说明） */
}

void LCD_DrawPoint(uint16_t x, uint16_t y, uint16_t color)
{
    if (x >= LCD_WIDTH || y >= LCD_HEIGHT)
    {
        return;             /* 越界保护：超出屏幕就别画 */
    }

    LCD_SetWindow(x, y, x, y);  /* 圈定一个 1x1 的窗口 */
    LCD_WR_REG(0x2C);           /* 开始写 GRAM */
    LCD_WR_DATA(color);
}

void LCD_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    uint32_t i;
    uint32_t total;

    if (w == 0U || h == 0U)
    {
        return;
    }
    /* 越界裁剪：只画屏幕内的部分 */
    if (x >= LCD_WIDTH)  { return; }
    if (y >= LCD_HEIGHT) { return; }
    if ((uint32_t)x + w > LCD_WIDTH)  { w = LCD_WIDTH  - x; }
    if ((uint32_t)y + h > LCD_HEIGHT) { h = LCD_HEIGHT - y; }

    LCD_SetWindow(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));
    LCD_WR_REG(0x2C);           /* 开始连续写 GRAM */

    /* 圈定窗口后，屏幕会把连续写进来的数据按顺序填满整个窗口，
     * 所以这里只管一个劲写颜色，不用管当前是哪个坐标——这正是 FSMC 快的地方。 */
    total = (uint32_t)w * (uint32_t)h;
    for (i = 0U; i < total; i++)
    {
        LCD_WR_DATA(color);
    }
}

void LCD_Clear(uint16_t color)
{
    LCD_FillRect(0U, 0U, LCD_WIDTH, LCD_HEIGHT, color);
}

/**
  * @brief 切换屏幕方向：写 MADCTL + 清屏
  * @note  只改显示扫描方向；触摸坐标变换由 bsp_touch.c 读同一张方向表同步生效。
  *        放在这里（LCD_Clear 之后）是因为它要调用 LCD_WR_REG/LCD_Clear，
  *        C 语言要求函数先定义后使用。
  */
void LCD_SetDirection(uint8_t index)
{
    LCD_DirIndex = (uint8_t)(index % LCD_DIR_COUNT);
    LCD_WR_REG(0x36);
    LCD_WR_DATA(LCD_DirTable[LCD_DirIndex].madctl);
    LCD_Clear(LCD_COLOR_BLACK);
}

/* 字符显示的核心函数：scale=放大倍数。
 * 原来的 LCD_ShowChar 固定 2 倍，现在抽成通用版，UI 可以放大到大数字。 */
void LCD_ShowCharScale(uint16_t x, uint16_t y, char ch, uint16_t fg, uint16_t bg, uint8_t scale)
{
    uint16_t i;
    uint8_t  col;
    uint8_t  bit;
    const LCD_Font_t *font = NULL;

    if (scale == 0U)
    {
        return;             /* 放大倍数不能是 0，否则画不出东西 */
    }

    /* ① 在字库表里找到这个字符 */
    for (i = 0U; i < g_lcdFontCount; i++)
    {
        if (g_lcdFont[i].code == (uint8_t)ch)
        {
            font = &g_lcdFont[i];
            break;
        }
    }
    if (font == NULL)
    {
        return;             /* 字库里没有这个字符，忽略不画 */
    }

    /* ② 逐列逐行画点：每个点放大成 scale x scale 的小方块
     *    scale=2 → 5x7 变 10x14（默认）；scale=4 → 20x28（大数字） */
    for (col = 0U; col < 5U; col++)
    {
        for (bit = 0U; bit < 7U; bit++)
        {
            uint16_t color = ((font->data[col] & (1U << bit)) != 0U) ? fg : bg;
            LCD_FillRect((uint16_t)(x + (uint16_t)col * scale),
                         (uint16_t)(y + (uint16_t)bit * scale),
                         scale, scale, color);
        }
    }
}

void LCD_ShowChar(uint16_t x, uint16_t y, char ch, uint16_t fg, uint16_t bg)
{
    LCD_ShowCharScale(x, y, ch, fg, bg, 2U);   /* 老接口：默认放大 2 倍 */
}

void LCD_ShowStringScale(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg, uint8_t scale)
{
    uint16_t offset = 0U;
    uint16_t step;

    if (str == NULL || scale == 0U)
    {
        return;
    }

    step = (uint16_t)(6U * scale);   /* 字符步进 = (5 宽 + 1 间隔) * 倍数 */

    while (*str != '\0')
    {
        LCD_ShowCharScale((uint16_t)(x + offset), y, *str, fg, bg, scale);
        offset = (uint16_t)(offset + step);
        str++;
    }
}

void LCD_ShowString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg)
{
    LCD_ShowStringScale(x, y, str, fg, bg, 2U);   /* 老接口：默认放大 2 倍 */
}
