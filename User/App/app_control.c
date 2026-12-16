#include "app_control.h"
#include "bsp_led.h"
#include "bsp_beep.h"
#include "bsp_usart.h"
#include "bsp_systick.h"
#include "bsp_dht11.h"

/* ============================================================================
 * 文件：app_control.c
 * 作用：本次作业的业务逻辑核心——状态机 + 500ms 自动换色 + 命令解析
 *
 * ── 上电后的行为 ────────────────────────────────────────────────────────
 *   LED 自动闪烁：红(500ms) → 绿(500ms) → 蓝(500ms) → 红 → 绿 → 蓝 ……
 *   一次只亮一种颜色。蜂鸣器默认不响。
 *
 * ── 串口发字符控制（115200 8N1，发一个字符即可，不用回车）──────────────
 *   '1' 三灯全亮（白）    '2' 三灯全灭
 *   '3' 蜂鸣器响          '4' 蜂鸣器停
 *   '0' 全停：灯灭 + 蜂鸣器停 + 停止自动闪烁
 *   只要动了灯（1/2），就退出自动闪烁，改成手动常亮/常灭。
 *   想恢复自动闪烁：按一次 RESET（程序从头跑，重新进入自动模式）。
 *
 * ── 按键（与串口等效，两种模式都一样）──────────────────────────────────
 *   K1 = 灯的亮/灭翻转（相当于交替发 '1' 和 '2'）
 *   K2 = 蜂鸣器响/停翻转（相当于交替发 '3' 和 '4'）
 *
 * ── 500ms 是怎么计时的 ──────────────────────────────────────────────────
 *   不靠 Delay_ms() 死等，而是读 SysTick 的全局毫秒计数：
 *   记下“上次换色的时刻”，当前时刻 - 上次时刻 >= 500 就换下一种颜色。
 *   等待的这 500ms 里 CPU 一直在主循环转，还能同时收串口、扫按键。
 *
 * ── DHT11 温湿度实时上报（本次新增）─────────────────────────────────────
 *   每 2 秒读一次 PE6 上的 DHT11，成功后主动通过串口发一行文本给电脑：
 *       HUM:52%RH TEMP:24C
 *   2 秒是传感器说明书的硬性下限，读太快会失败。
 *   电脑端的串口助手无需发任何命令，开着就能不断收到数据。
 * ==========================================================================*/

/* 每种颜色亮多久 */
#define LED_BLINK_PERIOD_MS   500U

/* 自动闪烁时当前亮的颜色序号：0=红 1=绿 2=蓝 */
#define COLOR_RED    0U
#define COLOR_GREEN  1U
#define COLOR_BLUE   2U
#define COLOR_COUNT  3U

/* ── 内部状态（只在本文件里可见）───────────────────────────────────────
 * 用 static 修饰，表示“私有变量”，别的文件看不到也改不了。 */
static uint8_t  s_ledAuto      = 1U;   /* 1=自动闪烁模式；0=手动/停止 */
static uint8_t  s_colorIndex   = COLOR_RED;
static uint32_t s_lastBlinkMs  = 0U;   /* 上次换色的时刻（毫秒） */
static uint8_t  s_cmdEchoOn    = 1U;   /* 收到命令是否回显，1=回显 */

/* DHT11 上次上报的时刻。初值给一个很大的"过去值"，让上电后第一次尽量早读；
 * 但 DHT11 说明书要求上电后先等 2 秒稳定，所以 CTRL_Init() 里会重设为当前时刻。 */
static uint32_t s_lastDhtMs    = 0U;

/**
  * @brief  自动闪烁时，点亮指定序号的颜色（先全灭，再只亮这一个）
  */
static void LED_ShowColor(uint8_t index)
{
    LED_AllOff();               /* 低电平点亮，AllOff 是“全置高” */

    switch (index)
    {
        case COLOR_RED:
            LED_On(LED_R_PIN);  /* PB5 拉低 -> 红灯亮 */
            break;
        case COLOR_GREEN:
            LED_On(LED_G_PIN);  /* PB0 拉低 -> 绿灯亮 */
            break;
        case COLOR_BLUE:
            LED_On(LED_B_PIN);  /* PB1 拉低 -> 蓝灯亮 */
            break;
        default:
            break;
    }
}

/**
  * @brief  初始化：进入自动闪烁模式，红灯先亮，蜂鸣器静音
  * @note   main.c 里在 GPIO 初始化之后调用一次
  */
void CTRL_Init(void)
{
    s_ledAuto     = 1U;
    s_colorIndex  = COLOR_RED;
    s_lastBlinkMs = SysTick_GetTick();   /* 从“现在”开始计时 */

    LED_ShowColor(s_colorIndex);         /* 一上电先亮红 */
    BEEP_OFF();

    /* DHT11 上电后内部要 2 秒完成初始化，这期间读会失败。
     * 把"上次读取时刻"设为现在，2 秒后才会第一次读，正好满足要求。 */
    s_lastDhtMs = SysTick_GetTick();
}

/**
  * @brief  退出自动闪烁，转入手动模式
  * @note   只要人为控制了灯（按键或串口），就调用它，
  *         这样下面的闪烁任务就不会再把颜色切回去。
  */
static void LED_EnterManual(void)
{
    s_ledAuto = 0U;
}

/**
  * @brief  【FreeRTOS 版专用】查询是否处于自动闪烁模式
  * @note   裸机版的换色逻辑在本文件内部（CTRL_LedBlinkTask）；
  *         FreeRTOS 版把换色挪到了 app_freertos.c 的 Task_LED 里，
  *         那个任务需要知道“有没有被命令接管”，就用这个函数问一声。
  *         两种模式共用同一份 s_ledAuto 状态，所以行为完全一致。
  */
uint8_t CTRL_IsLedAuto(void)
{
    return s_ledAuto;
}

/**
  * @brief  500ms 自动换色任务
  * @note   放在主循环里反复调用。只有处于自动模式才干活。
  *         用“无符号减法”算时间差，天然处理计数溢出回绕。
  */
static void CTRL_LedBlinkTask(void)
{
    uint32_t now;

    if (s_ledAuto == 0U)         /* 手动模式：不自动换色 */
    {
        return;
    }

    now = SysTick_GetTick();

    if ((now - s_lastBlinkMs) >= LED_BLINK_PERIOD_MS)
    {
        s_lastBlinkMs = now;     /* 更新“上次换色时刻” */

        s_colorIndex++;          /* 红->绿->蓝->红 */
        if (s_colorIndex >= COLOR_COUNT)
        {
            s_colorIndex = COLOR_RED;
        }

        LED_ShowColor(s_colorIndex);
    }
}

/**
  * @brief  DHT11 温湿度上报任务（每 2 秒一次）
  * @note   放在主循环里反复调用。只有到了 2 秒才真正读传感器。
  *         ★ 读 DHT11 要阻塞约 20ms（起始信号拉低 20ms），
  *           这期间主循环暂停，所以串口命令最多晚 20ms 响应，人感觉不到。
  *           电脑端不用发任何命令，开着串口助手就会自动收到温湿度。
  */
static void CTRL_Dht11ReportTask(void)
{
    uint8_t hum;
    uint8_t temp;
    char    msg[24];             /* 20 个字符 + '\0'，留 4 字节余量 */

    /* 没到 2 秒就直接返回，不做任何事 */
    if ((SysTick_GetTick() - s_lastDhtMs) < DHT11_REPORT_PERIOD_MS)
    {
        return;
    }
    s_lastDhtMs = SysTick_GetTick();   /* 记下这次读取的时刻，作为下次的基准 */

    /* 失败就悄悄跳过（比如没接传感器）；成功才发，避免每 2 秒刷一行错误刷屏 */
    if (DHT11_Read(&hum, &temp) == 0U)
    {
        return;
    }

    /* 手工拼字符串，不用 sprintf：Keil 里 sprintf 会拉进一大段格式化库，
     * 对这种固定格式的大脑壳杀鸡用牛刀。湿度/温度都在 0~99，两位足够。
     * 拼出来形如：HUM:52%RH TEMP:24C\r\n */
    msg[0]  = 'H';  msg[1]  = 'U';  msg[2]  = 'M';  msg[3]  = ':';
    msg[4]  = (char)('0' + (hum / 10U));    /* 湿度十位 */
    msg[5]  = (char)('0' + (hum % 10U));    /* 湿度个位 */
    msg[6]  = '%';  msg[7]  = 'R';  msg[8]  = 'H';  msg[9]  = ' ';
    msg[10] = 'T';  msg[11] = 'E';  msg[12] = 'M';  msg[13] = 'P';  msg[14] = ':';
    msg[15] = (char)('0' + (temp / 10U));   /* 温度十位 */
    msg[16] = (char)('0' + (temp % 10U));   /* 温度个位 */
    msg[17] = 'C';  msg[18] = '\r'; msg[19] = '\n';
    msg[20] = '\0';                          /* 字符串结尾，SendString 见到它才停 */

    USART1_SendString(msg);
}

/**
  * @brief  三灯全亮（偏白），退出自动闪烁
  */
void CTRL_LED_On(void)
{
    LED_EnterManual();
    LED_AllOn();                 /* 三个引脚全拉低 -> 三色一起亮 */
}

/**
  * @brief  三灯全灭，退出自动闪烁
  */
void CTRL_LED_Off(void)
{
    LED_EnterManual();
    LED_AllOff();
}

/**
  * @brief  灯亮/灭翻转，退出自动闪烁
  * @note   直接读 LED 的输出寄存器判断当前亮灭，状态和实际引脚永远一致。
  *         自动闪烁时某一瞬间通常是“亮”的，所以按 K1 会先把灯灭掉。
  */
void CTRL_LED_Toggle(void)
{
    LED_EnterManual();
    (void)LED_Toggle();
}

void CTRL_BEEP_On(void)
{
    BEEP_ON();
}

void CTRL_BEEP_Off(void)
{
    BEEP_OFF();
}

void CTRL_BEEP_Toggle(void)
{
    (void)BEEP_Toggle();
}

/**
  * @brief  全停：灯灭 + 蜂鸣器停 + 退出自动闪烁
  */
void CTRL_AllStop(void)
{
    LED_EnterManual();
    LED_AllOff();
    BEEP_OFF();
}

/**
  * @brief  执行一个串口命令字符
  * @param  ch: 收到的一个字节
  * @note   '1' 灯全亮  '2' 灯全灭  '3' 蜂鸣器响  '4' 蜂鸣器停  '0' 全停
  *         其他字符忽略（仍会回显），方便调试时看到自己发了什么。
  */
static void CTRL_ExecuteCmd(uint8_t ch)
{
    switch (ch)
    {
        case '1':  CTRL_LED_On();     break;
        case '2':  CTRL_LED_Off();    break;
        case '3':  CTRL_BEEP_On();    break;
        case '4':  CTRL_BEEP_Off();   break;
        case '0':  CTRL_AllStop();    break;
        default:   /* 未知命令：什么都不做 */ break;
    }
}

/**
  * @brief  主循环任务：自动闪烁 + 串口收命令
  * @note   两个模式（中断/循环）的主循环都调用它，所以功能完全一致。
  *         串口部分仍是查询方式：没收到数据立刻返回，不卡主循环。
  */
void CTRL_Task(void)
{
    uint8_t ch;

    /* ① 500ms 自动换色 */
    CTRL_LedBlinkTask();

    /* ② 串口收到字符 -> 回显 + 执行命令 */
    if (USART1_ReceiveByte(&ch) != 0U)
    {
        if (s_cmdEchoOn != 0U)
        {
            USART1_SendByte(ch);   /* 原样发回，电脑能看到发了什么 */
        }
        CTRL_ExecuteCmd(ch);       /* 解析并执行 0~4 命令 */
    }

    /* ③ DHT11：到 2 秒就读一次温湿度，主动发一行给电脑 */
    CTRL_Dht11ReportTask();
}
