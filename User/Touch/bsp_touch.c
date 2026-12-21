#include "bsp_touch.h"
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

/* ── 引脚宏：直接用库函数操作，方便小白对照原理图 ─────────────────────── */
#define TOUCH_CLK_PORT    GPIOE
#define TOUCH_CLK_PIN     GPIO_Pin_0
#define TOUCH_DIN_PORT    GPIOE
#define TOUCH_DIN_PIN     GPIO_Pin_2
#define TOUCH_DOUT_PORT   GPIOE
#define TOUCH_DOUT_PIN    GPIO_Pin_4
#define TOUCH_CS_PORT     GPIOD
#define TOUCH_CS_PIN      GPIO_Pin_13
#define TOUCH_IRQ_PORT    GPIOE
#define TOUCH_IRQ_PIN     GPIO_Pin_3

/* 把 IO 操作包成短名字，读写位一目了然 */
#define CLK_LOW()    GPIO_ResetBits(TOUCH_CLK_PORT,  TOUCH_CLK_PIN)
#define CLK_HIGH()   GPIO_SetBits(TOUCH_CLK_PORT,    TOUCH_CLK_PIN)
#define DIN_LOW()    GPIO_ResetBits(TOUCH_DIN_PORT,  TOUCH_DIN_PIN)
#define DIN_HIGH()   GPIO_SetBits(TOUCH_DIN_PORT,    TOUCH_DIN_PIN)
#define CS_LOW()     GPIO_ResetBits(TOUCH_CS_PORT,   TOUCH_CS_PIN)
#define CS_HIGH()    GPIO_SetBits(TOUCH_CS_PORT,     TOUCH_CS_PIN)
#define DIN_READ()   GPIO_ReadInputDataBit(TOUCH_DOUT_PORT, TOUCH_DOUT_PIN)
#define IRQ_READ()   GPIO_ReadInputDataBit(TOUCH_IRQ_PORT,  TOUCH_IRQ_PIN)

/* XPT2046 命令字：
 * 0xD0 = 1 101 0 0 00 → 起始位1 + 选X通道(101) + 12位精度(1) + 单端(0) + 省电(00)
 * 0x90 = 1 001 0 0 00 → 起始位1 + 选Y通道(001) + 12位精度(1) + 单端(0) + 省电(00) */
#define TOUCH_CMD_X       ( 0xD0U )
#define TOUCH_CMD_Y       ( 0x90U )

/* 每次读几个点取平均：电阻屏有噪声，多点平均更稳 */
#define TOUCH_SAMPLE_TIMES  ( 4U )

/**
  * @brief 用软件 SPI 写一个字节（8 位命令）
  * @note  在时钟的下降沿把 1 位放到 DIN 线上（高位先发）。
  */
static void TOUCH_WriteByte(uint8_t byte)
{
    uint8_t i;

    for (i = 0U; i < 8U; i++)
    {
        CLK_LOW();
        if ((byte & 0x80U) != 0U)
        {
            DIN_HIGH();
        }
        else
        {
            DIN_LOW();
        }
        CLK_HIGH();                 /* 上升沿，芯片采样 DIN */
        byte = (uint8_t)(byte << 1);  /* 移到下一位 */
    }
}

/**
  * @brief 用软件 SPI 读一个 12 位结果
  * @note  命令发完后，芯片要 1 个时钟的"忙"时间，然后才输出 12 位数据。
  *        所以先打 1 个空时钟丢掉忙信号，再打 12 个时钟读数据，
  *        最后凑够 16 个时钟（XPT2046 一次传输固定 16 个时钟）。
  */
static uint16_t TOUCH_Read12Bit(void)
{
    uint16_t value = 0U;
    uint8_t  i;

    CLK_LOW();
    CLK_HIGH();   /* 第 1 个时钟：跳过忙位 */

    for (i = 0U; i < 12U; i++)
    {
        CLK_LOW();
        CLK_HIGH();                 /* 上升沿读数据 */
        value = (uint16_t)(value << 1);
        if (DIN_READ() != 0U)
        {
            value |= 0x0001U;       /* 把读到的 1 位放到最低位 */
        }
    }

    /* 凑满 16 个时钟（还差 3 个），让本次传输完整结束 */
    for (i = 0U; i < 3U; i++)
    {
        CLK_LOW();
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

    /* ③ DOUT(PE4) 配成浮空输入：用来读芯片回传的数据 */
    GPIO_InitStructure.GPIO_Pin  = TOUCH_DOUT_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOE, &GPIO_InitStructure);

    /* ④ IRQ(PE3) 配上拉输入：没按时被上拉成高，按下时芯片拉低 */
    GPIO_InitStructure.GPIO_Pin  = TOUCH_IRQ_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOE, &GPIO_InitStructure);
}

uint8_t TOUCH_IsPressed(void)
{
    /* IRQ 低电平 = 按下。返回 1 表示按下 */
    return (IRQ_READ() == Bit_RESET) ? 1U : 0U;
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

    TOUCH_ReadRaw(&rawX, &rawY);

    /* 把 0~4095 的原始值按比例缩到 0~239 / 0~319。
     * ★ 如果发现点和实际位置镜像/颠倒，多半是屏贴反或接线方向不同，
     *   把下面两行换成 (TOUCH_RAW_MAX - rawX) 之类即可校准。 */
    *x = (uint16_t)((float)rawX * TOUCH_X_SCALE);
    *y = (uint16_t)((float)rawY * TOUCH_Y_SCALE);
}
