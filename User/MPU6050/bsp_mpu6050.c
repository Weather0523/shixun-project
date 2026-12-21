#include "bsp_mpu6050.h"
#include <stddef.h>        /* NULL 定义（ARMCC 不会自动包含，必须显式引入）*/

/* ============================================================================
 * 文件：bsp_mpu6050.c
 * 作用：用"软件模拟 I2C"驱动 GY-521（MPU6050），并实现步数统计
 *
 * ── 软件 I2C 是什么（两根线，四个动作）─────────────────────────────────────
 *   SCL = PC6（时钟）：主机一下一下拉低拉高，充当"节拍器"
 *   SDA = PC7（数据）：双向数据线，空闲时被上拉电阻拽成高电平
 *   四个基本动作：
 *     ① 起始 START ：SCL 高电平期间，SDA 从高变低   → "我要开始说话了"
 *     ② 写一位      ：SCL 低电平时放数据，SCL 拉高让对方采样（一拍一位）
 *     ③ 读一位      ：SCL 拉高时读 SDA 电平
 *     ④ 停止 STOP  ：SCL 高电平期间，SDA 从低变高   → "我说完了"
 *   引脚配成"开漏输出"（GPIO_Mode_Out_OD）：写 1 = 松开（靠上拉变高），
 *   写 0 = 主动拉低。因为总线上可能挂着模块自己的上拉，这样不会短路。
 *
 * ── MPU6050 读一个寄存器的固定流程 ─────────────────────────────────────────
 *   START → 发 0xD0(写地址) → 等应答 → 发寄存器号 → 等应答
 *         → 重新 START（不改总线，直接再来）→ 发 0xD1(读地址) → 等应答
 *         → 读 1 字节（最后字节回 NACK）→ STOP
 *   每次"等应答"：主机松手，从机把 SDA 拉低 = 收到，拉高 = 没收到。
 *   所以读出 0xFF 或者一直 NACK，第一嫌疑都是接线/供电。
 * ==========================================================================*/

/* ── 引脚操作宏：写 1=释放（上拉变高），写 0=拉低 ─────────────────────── */
#define SCL_H()      GPIO_SetBits(MPU_SCL_PORT,   MPU_SCL_PIN)
#define SCL_L()      GPIO_ResetBits(MPU_SCL_PORT, MPU_SCL_PIN)
#define SDA_H()      GPIO_SetBits(MPU_SDA_PORT,   MPU_SDA_PIN)
#define SDA_L()      GPIO_ResetBits(MPU_SDA_PORT, MPU_SDA_PIN)
#define SDA_READ()   GPIO_ReadInputDataBit(MPU_SDA_PORT, MPU_SDA_PIN)
#define SCL_READ()   GPIO_ReadInputDataBit(MPU_SCL_PORT, MPU_SCL_PIN)

/* 地址字节：7 位地址左移 1 位，最低位是"读/写"标志 */
#define MPU_ADDR_W   ( (uint8_t)(MPU6050_ADDR << 1) )         /* 0xD0：写 */
#define MPU_ADDR_R   ( (uint8_t)((MPU6050_ADDR << 1) | 1U) )  /* 0xD1：读 */

/* MPU6050 常用寄存器地址（数据手册 Register Map）*/
#define MPU_REG_SMPLRT_DIV     ( 0x19U )  /* 采样率分频：1kHz / (1+值) */
#define MPU_REG_CONFIG         ( 0x1AU )  /* 数字低通滤波 DLPF */
#define MPU_REG_GYRO_CONFIG    ( 0x1BU )  /* 陀螺仪量程 */
#define MPU_REG_ACCEL_CONFIG   ( 0x1CU )  /* 加速度量程 */
#define MPU_REG_ACCEL_XOUT_H   ( 0x3BU )  /* 加速度 X 高字节，往后连续 6 字节 */
#define MPU_REG_GYRO_XOUT_H    ( 0x43U )  /* 陀螺仪 X 高字节，往后 6 字节 */
#define MPU_REG_TEMP_OUT_H     ( 0x41U )  /* 温度高字节 */
#define MPU_REG_PWR_MGMT_1     ( 0x6BU )  /* 电源管理：bit6=1 睡眠，写 0 唤醒 */
#define MPU_REG_WHO_AM_I       ( 0x75U )  /* 身份证：固定返回 0x68 */

/* ── 步数算法的两个阈值（单位：合加速度幅值，1g ≈ 8192）──────────────────
 *   STEP_PEAK_UP  ：比"静立基线"高出多少才算一步的尖峰。数值越小越灵敏，
 *                   走路正常摆臂约 1.3g~1.6g，对应高出 0.3g~0.5g（2500~4000）。
 *   STEP_PEAK_DOWN：回落到基线以上多少以内才算"这一步结束"，防一个波峰
 *                   被算成好几步（回滞）。
 *   太灵敏（摆手也计步）就调大 UP；走快了计不够就调小 UP。 */
#define STEP_PEAK_UP          ( 3000 )
#define STEP_PEAK_DOWN        ( 1200 )
#define STEP_MIN_INTERVAL_MS  ( 250U )    /* 两步最短间隔，防抖 */

/* ── 内部状态（只在 bsp_mpu6050.c 里用）─────────────────────────────────── */
static uint16_t s_steps      = 0U;      /* 累计步数 */
static int32_t  s_gravBase   = 0;       /* 静立时的合加速度基线（慢速跟踪）*/
static uint8_t  s_gravReady  = 0U;      /* 0=还没采到第一帧做基线 */
static uint8_t  s_stepState  = 0U;      /* 0=等尖峰，1=已计一步、等回落 */
static uint32_t s_lastStepMs = 0U;      /* 上一步的时刻（毫秒）*/
static int16_t  s_lastMag    = 0;       /* 最近一次合加速度幅值（诊断用）*/
static uint8_t  s_diag       = MPU_DIAG_NACK;  /* 最近一次 Init 的诊断码 */
static uint8_t  s_who        = 0U;             /* 最近一次读到的 WHO_AM_I */
static uint8_t  s_idle       = 0U;             /* 空闲电平：bit1=SCL bit0=SDA */

/* ── 粗略微秒延时 ──────────────────────────────────────────────────────────
 * 软件 I2C 需要让电平稳定一下再读；72MHz 下循环几十 ns 一次，下面写法约
 * 0.1µs/次，稍微多绕几圈即可达到几微秒，保证逻辑分析仪都看不出毛病。 */
static void MPU_DelayUs(uint32_t count)
{
    volatile uint32_t i;
    volatile uint8_t  j;

    for (i = 0U; i < count; i++)
    {
        for (j = 0U; j < 12U; j++)
        {
        }
    }
}

/* ── 软件 I2C 底层动作 ──────────────────────────────────────────────────── */

/** @brief 起始信号：SCL 高时 SDA 下降沿 */
static void MPU_I2C_Start(void)
{
    SDA_H();
    SCL_H();
    MPU_DelayUs(4U);
    SDA_L();                 /* 关键：SCL 还是高的时候拉低 SDA */
    MPU_DelayUs(4U);
    SCL_L();                 /* 时钟拉低，进入数据位阶段 */
}

/** @brief 停止信号：SCL 高时 SDA 上升沿 */
static void MPU_I2C_Stop(void)
{
    SDA_L();
    MPU_DelayUs(4U);
    SCL_H();                 /* 先释放时钟 */
    MPU_DelayUs(4U);
    SDA_H();                 /* 关键：SCL 高的时候释放 SDA → 上升沿 */
    MPU_DelayUs(4U);
}

/** @brief 主机发完 8 位后等从机应答：返回 0=有应答，1=没应答(NACK) */
static uint8_t MPU_I2C_WaitAck(void)
{
    uint8_t nack;

    SDA_H();                 /* 松手，把 SDA 交给从机拉低 */
    MPU_DelayUs(4U);
    SCL_H();
    MPU_DelayUs(4U);
    nack = SDA_READ();       /* 读到 0 = 从机应答了 */
    SCL_L();
    MPU_DelayUs(2U);

    return nack;
}

/** @brief 发一个字节（高位先发） */
static void MPU_I2C_WriteByte(uint8_t data)
{
    uint8_t i;

    for (i = 0U; i < 8U; i++)
    {
        if ((data & 0x80U) != 0U)
        {
            SDA_H();
        }
        else
        {
            SDA_L();
        }
        MPU_DelayUs(2U);
        SCL_H();             /* 时钟高电平期间，从机采样这一位 */
        MPU_DelayUs(4U);
        SCL_L();
        data = (uint8_t)(data << 1);   /* 下一位挪到最高位 */
    }
}

/** @brief 读一个字节；ack=1 表示读完后拉低 SDA 告诉从机"还要下一个" */
static uint8_t MPU_I2C_ReadByte(uint8_t ack)
{
    uint8_t i;
    uint8_t value = 0U;

    SDA_H();                 /* 先把 SDA 交还给从机 */
    for (i = 0U; i < 8U; i++)
    {
        value = (uint8_t)(value << 1);
        SCL_H();
        MPU_DelayUs(4U);
        if (SDA_READ() != 0U)
        {
            value |= 0x01U;
        }
        SCL_L();
        MPU_DelayUs(2U);
    }

    /* 第 9 个时钟：主机应答 */
    if (ack != 0U)
    {
        SDA_L();
    }
    else
    {
        SDA_H();
    }
    MPU_DelayUs(2U);
    SCL_H();
    MPU_DelayUs(4U);
    SCL_L();
    SDA_H();                 /* 释放数据线 */

    return value;
}

/**
  * @brief  I2C 总线恢复：从机若被卡在"等下一个时钟"的半截传输里，SDA 可能被
  *         它一直拉低，之后所有通信都 NACK。这里主机会多打 9 个时钟 + STOP，
  *         让从机把这一字节吐完、释放总线。
  */
static void MPU_I2C_BusRecover(void)
{
    uint8_t i;

    SDA_H();
    SCL_H();
    MPU_DelayUs(4U);
    for (i = 0U; i < 9U; i++)
    {
        SCL_L();
        MPU_DelayUs(2U);
        SCL_H();
        MPU_DelayUs(2U);
    }
    /* 补一个 STOP，让所有从机回到空闲态 */
    SDA_L();
    MPU_DelayUs(2U);
    SCL_H();
    MPU_DelayUs(2U);
    SDA_H();
    MPU_DelayUs(4U);
}

/* ── MPU6050 寄存器读 / 写 ─────────────────────────────────────────────── */

/** @brief 写一个寄存器：0=成功，1=没应答 */
static uint8_t MPU_WriteReg(uint8_t reg, uint8_t val)
{
    MPU_I2C_Start();

    MPU_I2C_WriteByte(MPU_ADDR_W);
    if (MPU_I2C_WaitAck() != 0U)
    {
        MPU_I2C_Stop();
        return 1U;
    }

    MPU_I2C_WriteByte(reg);
    if (MPU_I2C_WaitAck() != 0U)
    {
        MPU_I2C_Stop();
        return 1U;
    }

    MPU_I2C_WriteByte(val);
    if (MPU_I2C_WaitAck() != 0U)
    {
        MPU_I2C_Stop();
        return 1U;
    }

    MPU_I2C_Stop();
    return 0U;
}

/** @brief 从 reg 起连续读 len 个字节（MPU6050 支持地址自动加一）*/
static uint8_t MPU_ReadRegs(uint8_t reg, uint8_t *buf, uint8_t len)
{
    uint8_t i;

    if ((buf == NULL) || (len == 0U))
    {
        return 1U;
    }

    MPU_I2C_Start();

    MPU_I2C_WriteByte(MPU_ADDR_W);
    if (MPU_I2C_WaitAck() != 0U)
    {
        MPU_I2C_Stop();
        return 1U;
    }

    MPU_I2C_WriteByte(reg);
    if (MPU_I2C_WaitAck() != 0U)
    {
        MPU_I2C_Stop();
        return 1U;
    }

    /* 重复起始：不发 STOP，直接换方向读 */
    MPU_I2C_Start();
    MPU_I2C_WriteByte(MPU_ADDR_R);
    if (MPU_I2C_WaitAck() != 0U)
    {
        MPU_I2C_Stop();
        return 1U;
    }

    for (i = 0U; i < len; i++)
    {
        /* 最后一个字节回 NACK，告诉从机"读完了，别再发" */
        buf[i] = MPU_I2C_ReadByte((uint8_t)((i == (uint8_t)(len - 1U)) ? 0U : 1U));
    }

    MPU_I2C_Stop();
    return 0U;
}

/** @brief 读一个寄存器（单字节）*/
static uint8_t MPU_ReadReg(uint8_t reg, uint8_t *out)
{
    return MPU_ReadRegs(reg, out, 1U);
}

/** @brief 把连续两字节拼成 16 位有符号数（高字节在前）*/
static int16_t MPU_MakeInt16(uint8_t hi, uint8_t lo)
{
    return (int16_t)(((uint16_t)hi << 8) | (uint16_t)lo);
}

/* ── 步数算法需要用到的整数开方（不用浮点库，省 Flash 且快）──────────────
 *   原理：逐位试 2 进制位（像手算开方），返回 floor(sqrt(x))。 */
static uint32_t MPU_ISqrt(uint32_t x)
{
    uint32_t res  = 0U;
    uint32_t bit  = (uint32_t)1UL << 30;

    while (bit > x)
    {
        bit >>= 2;
    }
    while (bit != 0U)
    {
        if (x >= (res + bit))
        {
            x   -= (res + bit);
            res  = (res >> 1) + bit;
        }
        else
        {
            res >>= 1;
        }
        bit >>= 2;
    }
    return res;
}

/* ── 对外接口 ───────────────────────────────────────────────────────────── */

/* 认得的 WHO_AM_I 返回值：0x68=正牌 MPU6050；其余是市面上常见的兼容芯片
 * （MPU6500/9250 等 GY-521 克隆板），加速度寄存器地址相同，照样能计步。 */
static uint8_t MPU_IsKnownId(uint8_t id)
{
    return ((id == 0x68U) || (id == 0x70U) || (id == 0x71U) || (id == 0x72U)) ? 1U : 0U;
}

uint8_t MPU6050_Init(void)
{
    uint8_t who = 0U;

    /* ① 开 GPIOC 时钟：F103 的 GPIO 都挂在 APB2 总线 */
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);

    /* ② PC6(SCL)、PC7(SDA) 配成开漏输出：
     *    写 1 时引脚"松手"，靠模块上的上拉电阻变高；写 0 主动拉低。
     *    开漏模式下输入寄存器还能读到真实电平，所以读 SDA 也用它。 */
    {
        GPIO_InitTypeDef GPIO_InitStructure;

        GPIO_InitStructure.GPIO_Pin   = MPU_SCL_PIN | MPU_SDA_PIN;
        GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_OD;
        GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
        GPIO_Init(GPIOC, &GPIO_InitStructure);
    }
    SCL_H();                 /* 空闲：两根线都释放为高 */
    SDA_H();
    MPU_DelayUs(20U);        /* 上电稳定，等一会儿 */

    /* ②a 先量一下两根线的空闲电平：正常被上拉电阻拉高 = 11
     *    （设为 2=SCL 1, SDA 1）。若为 00/0x，说明模块没供上电、GND 没接、
     *    或线接错脚被拉低 —— 后面读到的 ID:00 就是这种假应答。 */
    s_idle = (uint8_t)(((SCL_READ() != 0U) ? 2U : 0U) | ((SDA_READ() != 0U) ? 1U : 0U));

    /* ②b 重试时先恢复总线：上次若半途失败，从机可能还拉着 SDA 不放 */
    MPU_I2C_BusRecover();

    /* ③ 读 WHO_AM_I（0x75），正牌芯片返回 0x68 —— 这一读通说明接线没问题 */
    s_who = 0U;
    if (MPU_ReadReg(MPU_REG_WHO_AM_I, &who) != 0U)
    {
        s_diag = MPU_DIAG_NACK;
        return 1U;           /* 没应答：查 VCC(3.3V)/GND/SCL=PC6/SDA=PC7 */
    }
    s_who = who;
    if (MPU_IsKnownId(who) == 0U)
    {
        s_diag = MPU_DIAG_BADID;
        return 1U;           /* 读到了但不认识：兼容芯片 / AD0 悬空 / 读错线 */
    }

    /* ④ 唤醒芯片：上电默认睡在 low-power 模式，必须把 bit6 清 0 */
    if (MPU_WriteReg(MPU_REG_PWR_MGMT_1, 0x00U) != 0U)
    {
        s_diag = MPU_DIAG_WRITEFAIL;
        return 1U;
    }
    MPU_DelayUs(5000U);      /* 唤醒后等几毫秒起振 */

    /* ⑤ 配参数：这点决定读数的精度和噪声 */
    (void)MPU_WriteReg(MPU_REG_SMPLRT_DIV, 0x09U);   /* 1kHz/(1+9) = 100Hz 输出 */
    (void)MPU_WriteReg(MPU_REG_CONFIG, 0x03U);       /* DLPF 44Hz：滤掉手抖高频噪声 */
    (void)MPU_WriteReg(MPU_REG_GYRO_CONFIG, 0x00U);  /* 陀螺仪 ±250°/s */
    (void)MPU_WriteReg(MPU_REG_ACCEL_CONFIG, 0x00U); /* 加速度 ±2g：1g=16384，分辨率最高 */

    s_diag = MPU_DIAG_OK;
    return 0U;
}

uint8_t MPU6050_GetDiag(void)
{
    return s_diag;
}

uint8_t MPU6050_GetWhoAmI(void)
{
    return s_who;
}

uint8_t MPU6050_GetIdleLevel(void)
{
    return s_idle;
}

uint8_t MPU6050_ReadAccel(int16_t *ax, int16_t *ay, int16_t *az)
{
    uint8_t buf[6];

    if ((ax == NULL) || (ay == NULL) || (az == NULL))
    {
        return 1U;
    }

    /* 从 0x3B 连读 6 字节：X高 X低 Y高 Y低 Z高 Z低 */
    if (MPU_ReadRegs(MPU_REG_ACCEL_XOUT_H, buf, 6U) != 0U)
    {
        return 1U;
    }

    *ax = MPU_MakeInt16(buf[0], buf[1]);
    *ay = MPU_MakeInt16(buf[2], buf[3]);
    *az = MPU_MakeInt16(buf[4], buf[5]);
    return 0U;
}

uint8_t MPU6050_ReadGyro(int16_t *gx, int16_t *gy, int16_t *gz, int16_t *temp_raw)
{
    uint8_t buf[6];
    uint8_t tmp[2];

    if ((gx == NULL) || (gy == NULL) || (gz == NULL) || (temp_raw == NULL))
    {
        return 1U;
    }

    if (MPU_ReadRegs(MPU_REG_GYRO_XOUT_H, buf, 6U) != 0U)
    {
        return 1U;
    }
    if (MPU_ReadRegs(MPU_REG_TEMP_OUT_H, tmp, 2U) != 0U)
    {
        return 1U;
    }

    *gx = MPU_MakeInt16(buf[0], buf[1]);
    *gy = MPU_MakeInt16(buf[2], buf[3]);
    *gz = MPU_MakeInt16(buf[4], buf[5]);
    *temp_raw = MPU_MakeInt16(tmp[0], tmp[1]);
    return 0U;
}

uint8_t MPU6050_StepUpdate(int16_t ax, int16_t ay, int16_t az, uint32_t nowMs)
{
    int32_t  x;
    int32_t  y;
    int32_t  z;
    uint32_t sq;
    int32_t  mag;

    /* ① 算合加速度幅值：先把每轴右移 1 位，防止平方后 32 位溢出来
     *    右移后 1g ≈ 8192（±2g 量程 16384 的一半），阈值宏按这个刻度写。*/
    x = (int32_t)(ax >> 1);
    y = (int32_t)(ay >> 1);
    z = (int32_t)(az >> 1);
    sq = (uint32_t)(x * x) + (uint32_t)(y * y) + (uint32_t)(z * z);
    mag = (int32_t)MPU_ISqrt(sq);
    s_lastMag = (int16_t)mag;

    /* ② 第一帧：当作静立基线，不计步 */
    if (s_gravReady == 0U)
    {
        s_gravBase  = mag;
        s_gravReady = 1U;
        s_stepState = 0U;
        return 0U;
    }

    /* ③ 慢速跟踪基线（只有接近基线时才跟，避免被迈步尖峰带跑偏） */
    if ((mag > (s_gravBase - 800)) && (mag < (s_gravBase + 800)))
    {
        s_gravBase += ((mag - s_gravBase) >> 4);   /* 1/16 低通：慢速跟随 */
    }

    /* ④ 峰值检测（带延滞 + 最小间隔）：
     *    state=0：幅值冲过 基线+UP → 算一步，state 置 1；
     *    state=1：幅值回落到 基线+DOWN 以下 → 这一步结束，state 清 0，
     *             下次再冲高才计。 */
    if (s_stepState == 0U)
    {
        if (mag > (s_gravBase + STEP_PEAK_UP))
        {
            if ((uint32_t)(nowMs - s_lastStepMs) >= STEP_MIN_INTERVAL_MS)
            {
                s_stepState = 1U;
                s_lastStepMs = nowMs;
                if (s_steps < 65535U)
                {
                    s_steps++;
                }
                return 1U;
            }
        }
    }
    else
    {
        if (mag < (s_gravBase + STEP_PEAK_DOWN))
        {
            s_stepState = 0U;
        }
    }

    return 0U;
}

uint16_t MPU6050_GetSteps(void)
{
    return s_steps;
}

void MPU6050_ResetSteps(void)
{
    s_steps      = 0U;
    s_gravReady  = 0U;
    s_stepState  = 0U;
    s_lastStepMs = 0U;
}

int16_t MPU6050_GetLastMag(void)
{
    return s_lastMag;
}
