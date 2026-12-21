#include "bsp_lcd.h"
#include "bsp_lcd_font.h"
#include "bsp_delay.h"     /* Delay_ms：复位和初始化时序要用 */
#include <stddef.h>        /* NULL 定义（ARMCC 不会自动包含，必须显式引入）*/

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

    /* ② 背光 PD12：普通推挽输出，先拉低（灭），初始化完再点亮 */
    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_12;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOD, &GPIO_InitStructure);
    GPIO_ResetBits(GPIOD, GPIO_Pin_12);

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
    LCD_WR_DATA(0x48);             /* 竖屏，BGR，从上到下从左到右 */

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
    GPIO_SetBits(GPIOD, GPIO_Pin_12);  /* ④ 开背光 */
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

void LCD_ShowChar(uint16_t x, uint16_t y, char ch, uint16_t fg, uint16_t bg)
{
    uint16_t i;
    uint8_t  col;
    uint8_t  bit;
    const LCD_Font_t *font = NULL;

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

    /* ② 逐列逐行画点：每个点放大成 2x2，于是 5x7 → 10x14 像素 */
    for (col = 0U; col < 5U; col++)
    {
        for (bit = 0U; bit < 7U; bit++)
        {
            uint16_t color = ((font->data[col] & (1U << bit)) != 0U) ? fg : bg;
            LCD_FillRect((uint16_t)(x + (uint16_t)col * 2U),
                         (uint16_t)(y + (uint16_t)bit * 2U),
                         2U, 2U, color);
        }
    }
}

void LCD_ShowString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg)
{
    uint16_t offset = 0U;

    if (str == NULL)
    {
        return;
    }

    /* 每个字符占 12 像素（10 宽 + 2 间隔），依次往右排 */
    while (*str != '\0')
    {
        LCD_ShowChar((uint16_t)(x + offset), y, *str, fg, bg);
        offset = (uint16_t)(offset + 12U);
        str++;
    }
}
