#include "bsp_touch.h"
#include "bsp_lcd.h"       /* 方向表：触摸坐标变换和屏幕方向绑定，切 'd' 时同步 */
#include <stddef.h>        /* NULL 定义（ARMCC 不会自动包含，必须显式引入）*/

/* ============================================================================
 * 文件：bsp_touch.c
 * 作用：软件模拟 SPI 读 XPT2046 的 X/Y 坐标
 *
 * ── SPI 是什么（三根线）───────────────────────────────────────────────────
 *   CS   片选：拉低表示"我要跟你通信了"
 *   DCLK 时钟：主机一下一下地打拍子，一个脉冲传一位
 *   DIN  主机→芯片：主机在时钟节拍下把命令位送过去
 *   DOUT 芯片→主机：芯片在时钟节拍下把结果位送回来
 *   虽然叫"三线/四线 SPI"，本质是"你说一句、我答一句"的移位过程。
 *
 * ── 读坐标的过程 ──────────────────────────────────────────────────────────
 *   ① 拉低 CS 选中芯片
 *   ② 发 8 位命令：0xD0=读 X，0x90=读 Y（命令里含"12位精度、单端输入"设置）
 *   ③ 再打 16 个时钟，把芯片返回的 16 位数据移位读进来（有效的是其中 12 位）
 *   ④ 拉高 CS 结束
 * ==========================================================================*/

/* ── 引脚宏：直接用库函数操作，方便小白对照原理图 ───────────────────────
 *  ★★ 2026-12-21 16:17 根因修正：PE3/PE4 之前写反了！
 *     野火指南者官方定义（f103 标准库 bsp_xpt2046_lcd.h）：
 *       DCLK=PE0, DIN(MOSI)=PE2, DOUT(MISO)=PE3, CS=PD13, PENIRQ=PE4
 *     旧代码把 DOUT 写成 PE4、PENIRQ 写成 PE3：
 *       - 读数据读到的是 IRQ 脚 → 未按恒为高，12 位全 1（4095）
 *       - 读 IRQ 读到的是 DOUT 脚 → 浮空乱跳，判"按下"失效
 *     两条判据同时失效 → 从第一版起就"怎么摸都没反应"。
 *     引脚和原理图排座顺位一致：PE3=DOUT(21脚)、PE4=PENIRQ(25脚)。 */
#define TOUCH_CLK_PORT    GPIOE
#define TOUCH_CLK_PIN     GPIO_Pin_0    /* DCLK   */
#define TOUCH_DIN_PORT    GPIOE
#define TOUCH_DIN_PIN     GPIO_Pin_2    /* DIN    */
#define TOUCH_DOUT_PORT   GPIOE
#define TOUCH_DOUT_PIN    GPIO_Pin_3    /* DOUT   ★PE3，不是 PE4 */
#define TOUCH_CS_PORT     GPIOD
#define TOUCH_CS_PIN      GPIO_Pin_13   /* CS#    */
#define TOUCH_IRQ_PORT    GPIOE
#define TOUCH_IRQ_PIN     GPIO_Pin_4    /* PENIRQ ★PE4，不是 PE3 */

/* 把 IO 操作包成短名字，读写位一目了然 */
#define CLK_LOW()    GPIO_ResetBits(TOUCH_CLK_PORT,  TOUCH_CLK_PIN)
#define CLK_HIGH()   GPIO_SetBits(TOUCH_CLK_PORT,    TOUCH_CLK_PIN)
#define DIN_LOW()    GPIO_ResetBits(TOUCH_DIN_PORT,  TOUCH_DIN_PIN)
#define DIN_HIGH()   GPIO_SetBits(TOUCH_DIN_PORT,    TOUCH_DIN_PIN)
#define CS_LOW()     GPIO_ResetBits(TOUCH_CS_PORT,   TOUCH_CS_PIN)
#define CS_HIGH()    GPIO_SetBits(TOUCH_CS_PORT,     TOUCH_CS_PIN)
#define DIN_READ()   GPIO_ReadInputDataBit(TOUCH_DOUT_PORT, TOUCH_DOUT_PIN)
#define IRQ_READ()   GPIO_ReadInputDataBit(TOUCH_IRQ_PORT,  TOUCH_IRQ_PIN)

/* XPT2046 命令字（和野火官方 bsp_xpt2046_lcd.h 一致）：
 *   0x90 → 检测 X 方向坐标
 *   0xD0 → 检测 Y 方向坐标
 * ★ 之前 X/Y 命令写反，配合 PE3/PE4 写反，坐标怎么都读不出来。 */
#define TOUCH_CMD_X       ( 0x90U )
#define TOUCH_CMD_Y       ( 0xD0U )

/* 每次读几个点取平均：电阻屏有噪声，多点平均更稳 */
#define TOUCH_SAMPLE_TIMES  ( 4U )

/**
  * @brief 粗略微秒延时（和野火官方 XPT2046_DelayUS 同款写法）
  * @note  XPT2046 最大时钟约 2MHz，72MHz 下 GPIO 翻转太快芯片跟不上；
  *        每个时钟半周期要拉出约 5µs，官方例程就是这么做的。
  */
static void TOUCH_DelayUs(uint32_t ulCount)
{
    volatile uint32_t i;

    for (i = 0U; i < ulCount; i++)
    {
        volatile uint8_t uc = 12U;
        while (uc-- != 0U)
        {
        }
    }
}

/**
  * @brief 用软件 SPI 写一个字节（8 位命令）
  * @note  完全照野火官方时序：放数据 → 延时 → 上升沿采样 → 延时 → 回低电平。
  */
static void TOUCH_WriteByte(uint8_t byte)
{
    uint8_t i;

    DIN_LOW();
    CLK_LOW();

    for (i = 0U; i < 8U; i++)
    {
        if ((byte & 0x80U) != 0U)
        {
            DIN_HIGH();
        }
        else
        {
            DIN_LOW();
        }
        TOUCH_DelayUs(5U);
        CLK_HIGH();                 /* 上升沿，芯片采样 DIN */
        TOUCH_DelayUs(5U);
        CLK_LOW();
        byte = (uint8_t)(byte << 1);  /* 移到下一位 */
    }
}

/**
  * @brief 用软件 SPI 读一个 12 位结果
  * @note  照野火官方 ReadCMD：低电平期间读 DOUT，再拉高产生下一个沿。
  *        ★ 之前是"先拉高再读"，且没延时，时序和官方不一致。
  */
static uint16_t TOUCH_Read12Bit(void)
{
    uint16_t value = 0U;
    uint8_t  i;

    DIN_LOW();
    CLK_HIGH();

    for (i = 0U; i < 12U; i++)
    {
        CLK_LOW();
        value = (uint16_t)(value << 1);
        if (DIN_READ() != 0U)
        {
            value |= 0x0001U;       /* 12 位，高位先出 */
        }
        CLK_HIGH();
    }

    return value;
}

/**
  * @brief 按给定命令读一次坐标原始值
  */
static uint16_t TOUCH_ReadCoord(uint8_t cmd)
{
    uint16_t value;

    CS_LOW();                       /* 选中芯片 */
    TOUCH_WriteByte(cmd);           /* 发命令：读 X 或读 Y */
    TOUCH_DelayUs(1U);              /* 等 ADC 转换完成（官方也有这一步）*/
    value = TOUCH_Read12Bit();      /* 读回 12 位结果 */
    CS_HIGH();                      /* 取消选中 */

    return value;
}

/* ============ 对外函数 ============ */

void TOUCH_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    /* ① 开时钟：DCLK/IRQ 在 GPIOE，CS 在 GPIOD */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOE | RCC_APB2Periph_GPIOD, ENABLE);

    /* ② DCLK(PE0)、DIN(PE2)、CS(PD13) 配成推挽输出 */
    GPIO_InitStructure.GPIO_Pin   = TOUCH_CLK_PIN | TOUCH_DIN_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOE, &GPIO_InitStructure);

    GPIO_InitStructure.GPIO_Pin   = TOUCH_CS_PIN;
    GPIO_Init(GPIOD, &GPIO_InitStructure);
    CS_HIGH();                      /* 初始不选中 */
    CLK_HIGH();                     /* 时钟空闲为高 */

    /* ③ DOUT(PE3) 配上拉输入：读芯片回传的数据（野火官方也用 IPU，
     *    浮空输入在 CS 拉高后会悬空，读数乱跳）*/
    GPIO_InitStructure.GPIO_Pin  = TOUCH_DOUT_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOE, &GPIO_InitStructure);

    /* ④ PENIRQ(PE4) 配上拉输入：没按时被上拉成高，按下时芯片拉低 */
    GPIO_InitStructure.GPIO_Pin  = TOUCH_IRQ_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOE, &GPIO_InitStructure);
}

/* 判为"按下"的原始坐标下限：XPT2046 没按时读到的是接近 0 或 4095 的乱值，
 * 真按下时坐标会落在中间区。用这个区间做兜底，防 PENIRQ 脚接触不良。 */
#define TOUCH_VALID_MIN   ( 100U )
#define TOUCH_VALID_MAX   ( 3995U )

uint8_t TOUCH_IsPressed(void)
{
    uint16_t x1, y1, x2, y2;

    /* 主判据：IRQ 低电平 = 按下（最快，不用动 SPI） */
    if (IRQ_READ() == Bit_RESET)
    {
        return 1U;
    }

    /* 兜底判据：有些屏幕模块 PENIRQ 没引出/上拉不足，IRQ 一直是高。
     * ★ 上一版这里调 TOUCH_ReadRaw()：一次读 4 轮 × 2 通道 = 8 次 SPI，
     *   而且未按时 ADC 悬空读数会乱跳，偶尔落进有效区就误判"一直按下"。
     *   配合任务里的 while(等松手) 会把 LCD 任务卡死 —— 表现就是"触摸没反应"。
     *   现在改成：连读 2 次，都落在有效区且两次接近（差值<120）才算真按下。 */
    x1 = TOUCH_ReadCoord(TOUCH_CMD_X);
    y1 = TOUCH_ReadCoord(TOUCH_CMD_Y);
    if ((x1 < TOUCH_VALID_MIN) || (x1 > TOUCH_VALID_MAX) ||
        (y1 < TOUCH_VALID_MIN) || (y1 > TOUCH_VALID_MAX))
    {
        return 0U;
    }

    x2 = TOUCH_ReadCoord(TOUCH_CMD_X);
    y2 = TOUCH_ReadCoord(TOUCH_CMD_Y);
    if ((x2 < TOUCH_VALID_MIN) || (x2 > TOUCH_VALID_MAX) ||
        (y2 < TOUCH_VALID_MIN) || (y2 > TOUCH_VALID_MAX))
    {
        return 0U;
    }

    /* 真按住时电阻屏坐标很稳；悬空乱跳时两次差值通常很大 */
    {
        int16_t dx = (int16_t)x1 - (int16_t)x2;
        int16_t dy = (int16_t)y1 - (int16_t)y2;
        if ((dx < -120) || (dx > 120) || (dy < -120) || (dy > 120))
        {
            return 0U;
        }
    }

    return 1U;
}

/**
  * @brief 诊断用：直接读 PENIRQ 引脚电平（0=按下，1=松开）
  * @note  烧录后若发现"摸了没反应"，可在状态栏/串口看这个值：
  *        按住时仍为 1 → 是 PENIRQ 没接好，走上面的坐标兜底；
  *        按住时变 0 → 引脚没问题，问题在坐标映射或按键命中判断。
  */
uint8_t TOUCH_ReadIRQ(void)
{
    return (uint8_t)IRQ_READ();
}

/**
  * @brief 诊断用：读未做任何方向变换的原始 ADC 值
  */
void TOUCH_ReadRawOnce(uint16_t *x, uint16_t *y)
{
    if (x != NULL && y != NULL)
    {
        *x = TOUCH_ReadCoord(TOUCH_CMD_X);
        *y = TOUCH_ReadCoord(TOUCH_CMD_Y);
    }
}

void TOUCH_ReadRaw(uint16_t *x, uint16_t *y)
{
    uint32_t sumX = 0U;
    uint32_t sumY = 0U;
    uint8_t  i;

    if (x == NULL || y == NULL)
    {
        return;
    }

    /* 连读 4 次求平均，滤掉电阻屏的抖动 */
    for (i = 0U; i < TOUCH_SAMPLE_TIMES; i++)
    {
        sumX += TOUCH_ReadCoord(TOUCH_CMD_X);
        sumY += TOUCH_ReadCoord(TOUCH_CMD_Y);
    }

    *x = (uint16_t)(sumX / TOUCH_SAMPLE_TIMES);
    *y = (uint16_t)(sumY / TOUCH_SAMPLE_TIMES);
}

void TOUCH_ReadXY(uint16_t *x, uint16_t *y)
{
    uint16_t rawX;
    uint16_t rawY;
    uint16_t px;
    uint16_t py;
    const LCD_DirCfg_t *dir;   /* 指向屏幕方向表的当前项 */

    TOUCH_ReadRaw(&rawX, &rawY);

    /* ① 从屏幕方向表取变换参数（串口发 'd' 换方向时，这里自动跟着变） */
    dir = &LCD_DirTable[LCD_DirIndex];

    /* ② 按方向表交换 X/Y（MV=1 横屏时行列交换） */
    if (dir->swapXY != 0U)
    {
        px = rawY;
        py = rawX;
    }
    else
    {
        px = rawX;
        py = rawY;
    }

    /* ③ 按方向表取反：镜像哪一轴，那一轴就 (MAX - 值) */
    if (dir->mirrorX != 0U)
    {
        px = (uint16_t)(TOUCH_RAW_MAX - px);
    }
    if (dir->mirrorY != 0U)
    {
        py = (uint16_t)(TOUCH_RAW_MAX - py);
    }

    /* ④ 把 0~4095 缩放到屏幕像素坐标（240x320） */
    *x = (uint16_t)((float)px * TOUCH_X_SCALE);
    *y = (uint16_t)((float)py * TOUCH_Y_SCALE);
}
