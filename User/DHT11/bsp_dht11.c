#include "bsp_dht11.h"
#include "bsp_delay.h"     /* Delay_ms(20)：起始信号的 18~30ms 低电平 */

/* ============================================================================
 * 文件：bsp_dht11.c
 * 作用：按奥松 DHT11 说明书（2022-12）实现单总线读取
 *
 * ── 为什么不用现有的 Delay_us() ──────────────────────────────────────────
 *   bsp_delay.c 的 Delay_us() 是"数空循环"估出来的，误差随优化等级变化。
 *   DHT11 的数据位靠高电平持续 24µs 还是 71µs 来区分 0/1，
 *   判定阈值卡在 50µs 附近，空循环误差可能让它读错。
 *   所以这里改用【DWT 周期计数器】：Cortex-M3 内核自带的一个 32 位计数器，
 *   每个时钟周期 +1。72MHz 下 1µs = 72 个周期，计时是硬准确的。
 *   ★ 它是内核调试组件，不是 TIM1~TIM8，也不占用 SysTick，
 *     所以不影响原有的 500ms 红绿蓝心跳。
 * ==========================================================================*/

/* ── DWT 寄存器（core_cm3.h 这个版本没帮我们定义，直接给地址）────────────
 *   DWT_CTRL   : 控制寄存器，bit0 = CYCCNTENA（使能计数器）
 *   DWT_CYCCNT : 32 位周期计数值
 *   DEMCR      : 调试异常控制寄存器，bit24 = TRCENA（先开这个时钟，DWT 才工作）*/
#define DWT_CTRL           (*(volatile uint32_t *)0xE0001000UL)
#define DWT_CYCCNT         (*(volatile uint32_t *)0xE0001004UL)
#define DEMCR              (*(volatile uint32_t *)0xE000EDFCUL)
#define DEMCR_TRCENA       (1UL << 24)
#define DWT_CYCCNTENA      (1UL << 0)

/* 72MHz 下 1µs 对应多少个时钟周期；SystemCoreClock 由 SystemInit() 设为 72000000 */
#define DHT11_CYC_PER_US   (SystemCoreClock / 1000000UL)
#define DHT11_US(x)        ((uint32_t)(x) * DHT11_CYC_PER_US)

/* 每个等待步骤的超时上限。正常一步最长是应答低 83µs / 应答高 87µs，
 * 取 100µs 足够；真没接传感器时靠它跳出，避免死循环卡住主程序。 */
#define DHT11_WAIT_TIMEOUT_US   100UL

/* 数据位判定阈值：0 的高电平 23~27µs，1 的高电平 68~74µs，
 * 中间取 50µs。大于 50 判 1，否则判 0。 */
#define DHT11_BIT_THRESHOLD_US  50UL

/**
  * @brief  把 PE6 切成"开漏输出"或"浮空输入"
  * @param  mode: GPIO_Mode_Out_OD（主机发命令）或 GPIO_Mode_IN_FLOATING（听传感器）
  * @note   单总线的核心就是这一来一回：
  *         输出低 = 主机主动拉低总线；输出高 = 撒手（开漏输出高电平不驱动，靠上拉拉高）；
  *         输入   = 主机松口，看传感器把总线拉成什么电平。
  */
static void DHT11_SetMode(GPIOMode_TypeDef mode)
{
    GPIO_InitTypeDef GPIO_InitStructure;

    GPIO_InitStructure.GPIO_Pin   = DHT11_GPIO_PIN;
    GPIO_InitStructure.GPIO_Mode  = mode;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DHT11_GPIO_PORT, &GPIO_InitStructure);
}

/**
  * @brief  初始化：开 GPIOE 时钟、启动 DWT 计数器、把总线置于空闲高电平
  */
void DHT11_GPIO_Config(void)
{
    /* ① 开 GPIOE 时钟。不开时钟，后面写 PE6 的寄存器一律无效。 */
    RCC_APB2PeriphClockCmd(DHT11_GPIO_CLK, ENABLE);

    /* ② 启动 DWT 周期计数器：先开跟踪时钟(TRCENA)，再清零，再使能计数。 */
    DEMCR      |= DEMCR_TRCENA;
    DWT_CYCCNT  = 0UL;
    DWT_CTRL   |= DWT_CYCCNTENA;

    /* ③ PE6 配成开漏输出并输出高 = 释放总线，空闲电平由上拉电阻拉到 3.3V。
     *    之后每次读数据时 DHT11_Read() 会自己切模式，读完保持输入。 */
    DHT11_SetMode(GPIO_Mode_Out_OD);
    GPIO_SetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);
}

/**
  * @brief  等待总线变成指定电平，带超时保护
  * @param  want : Bit_SET(等变高) 或 Bit_RESET(等变低)
  * @retval 1 = 等到了；0 = 超时（传感器没接 / 坏 / 时序错）
  */
static uint8_t DHT11_WaitLevel(uint8_t want)
{
    uint32_t start = DWT_CYCCNT;

    while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) != want)
    {
        /* 无符号减法处理 CYCCNT 溢出回绕；超时立即返回，绝不卡死主循环 */
        if ((DWT_CYCCNT - start) > DHT11_US(DHT11_WAIT_TIMEOUT_US))
        {
            return 0U;
        }
    }
    return 1U;
}

/**
  * @brief  读取一次温湿度
  * @param  hum  : 输出，湿度整数（%RH），如 52
  * @param  temp : 输出，温度整数（℃），如 24
  * @retval 1 = 成功且校验通过；0 = 失败
  *
  * ── 完整时序（对照说明书表 7）──────────────────────────────────────────
  *   1) 主机把总线拉低 20ms（要求 18~30ms），通知传感器准备；
  *   2) 主机撒手（切输入），等传感器回答；
  *   3) 传感器拉低 83µs，再拉高 87µs —— 这两段是"我在"的应答；
  *   4) 接着发 40bit。每 bit 固定先低 54µs，然后：
  *        高电平约 24µs → 数据 0
  *        高电平约 71µs → 数据 1
  *      本函数用 DWT 量出高电平实际宽度，跟 50µs 阈值一比即可判定。
  *   5) 5 个字节拼起来，校验和不对就丢弃这一帧。
  */
uint8_t DHT11_Read(uint8_t *hum, uint8_t *temp)
{
    uint8_t bytes[5] = {0U, 0U, 0U, 0U, 0U};
    uint8_t i, j;
    uint32_t t0, widthUs;
    uint8_t sum;

    /* ── 第 1 步：主机发起始信号（拉低 20ms）──────────────────────────── */
    DHT11_SetMode(GPIO_Mode_Out_OD);          /* 切成开漏输出，主机掌握总线 */
    GPIO_ResetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);  /* 拉低 */
    Delay_ms(20U);                            /* 保持 20ms，符合 18~30ms 要求 */

    /* ── 第 2 步：主机撒手 ─────────────────────────────────────────────── */
    GPIO_SetBits(DHT11_GPIO_PORT, DHT11_GPIO_PIN);    /* 输出高 = 开漏撒手 */
    DHT11_SetMode(GPIO_Mode_IN_FLOATING);     /* 切输入，接下来听传感器说 */
    /* 说明书 Tgo：主机释放后 10~35µs 传感器开始应答，这里等它把总线拉低 */
    if (DHT11_WaitLevel(Bit_RESET) == 0U) { return 0U; }   /* 等应答低 */

    /* ── 第 3 步：等应答的 83µs 低结束、87µs 高结束 ───────────────────── */
    if (DHT11_WaitLevel(Bit_SET) == 0U)   { return 0U; }   /* 低→高，应答低结束 */
    /* 高电平结束（变低）后紧接着就是第一个数据位的低电平，
     * 所以下面循环里每一步都从"当前高电平结束"开始对齐。 */

    /* ── 第 4 步：读 40bit（5 字节 × 8 位）─────────────────────────────── */
    for (i = 0U; i < 5U; i++)
    {
        for (j = 0U; j < 8U; j++)
        {
            /* 每个数据位：先等当前高电平结束（变低） */
            if (DHT11_WaitLevel(Bit_RESET) == 0U) { return 0U; }
            /* 再等这 54µs 的低电平结束（变高） */
            if (DHT11_WaitLevel(Bit_SET) == 0U)   { return 0U; }

            /* 现在总线刚变高，量高电平持续了多久 */
            t0 = DWT_CYCCNT;
            while (GPIO_ReadInputDataBit(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == Bit_SET)
            {
                if ((DWT_CYCCNT - t0) > DHT11_US(DHT11_WAIT_TIMEOUT_US))
                {
                    return 0U;   /* 防死循环 */
                }
            }
            widthUs = (DWT_CYCCNT - t0) / DHT11_CYC_PER_US;

            /* 高位先发：第 0 位放进 bit7，第 7 位放进 bit0 */
            if (widthUs > DHT11_BIT_THRESHOLD_US)
            {
                bytes[i] |= (uint8_t)(1U << (7U - j));   /* >50µs → 数据 1 */
            }
            /* ≤50µs → 数据 0，对应位保持 0 即可 */
        }
    }

    /* ── 第 5 步：校验 ─────────────────────────────────────────────────── */
    sum = (uint8_t)(bytes[0] + bytes[1] + bytes[2] + bytes[3]);
    if (sum != bytes[4])
    {
        return 0U;   /* 校验和不符，这帧数据不可信，丢弃 */
    }

    /* 湿度只取整数部分（DHT11 分辨率 1%RH，小数位通常是 0）；
     * 温度取整数部分，小数的最低 7 位是小数、最高位 bit7 是符号（这里忽略符号）。 */
    *hum  = bytes[0];
    *temp = bytes[2];

    /* 读完保持输入状态，总线由上拉维持高电平，等待下一次起始信号 */
    DHT11_SetMode(GPIO_Mode_IN_FLOATING);
    return 1U;
}

/*********************************************END OF FILE**********************/
