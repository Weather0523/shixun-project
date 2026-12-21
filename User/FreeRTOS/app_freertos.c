#include "app_freertos.h"

/* ============================================================================
 * 文件：app_freertos.c
 * 作用：把原来“一个大 while(1) 里轮流干四件事”改造成 FreeRTOS 多任务
 *
 * ── 改造前后对比（这是理解 RTOS 的关键）──────────────────────────────────
 *   【改造前 · 裸机】
 *       while(1) {
 *           CTRL_Task();   // 里面依次：查500ms换色、查串口、查2s读DHT11
 *       }
 *       问题：DHT11 读一次要卡 20ms，这 20ms 里串口来了命令只能干等。
 *
 *   【改造后 · FreeRTOS】
 *       4 个任务各自 while(1)，各自 vTaskDelay 让出 CPU：
 *         LED 任务    —— 每 500ms 换一色
 *         DHT11 任务  —— 每 2000ms 读一次（那 20ms 阻塞只卡它自己）
 *         串口任务    —— 收到字符就往队列发命令
 *         按键任务    —— 检测到按键就往队列发命令
 *         控制任务    —— 守着队列，收到命令统一执行动作
 *         LCD 显示任务 —— 每 500ms 把温湿度刷到 3.2 寸屏 + 检测触摸（本次新增）
 *       DHT11 卡住的 20ms 里，其他低优先级任务照常运行 —— 这就是 RTOS 的价值。
 *
 * ── 为什么用队列 ─────────────────────────────────────────────────────────
 *   串口和按键都能产生“控制命令”。如果它们直接去改 LED 状态，两个任务
 *   同时写就会打架。正确做法：都把命令塞进同一个队列，由一个“控制任务”
 *   串行地取出来执行——同一时刻只有一个任务动硬件，天然没有竞争。
 * ==========================================================================*/

/* FreeRTOS 内核头文件：任务、队列、信号量都在这里声明 */
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"

/* 本工程已有的驱动层 */
#include "stm32f10x.h"
#include "bsp_led.h"
#include "bsp_beep.h"
#include "bsp_key.h"
#include "bsp_usart.h"
#include "bsp_dht11.h"
#include "bsp_lcd.h"      /* LCD 底层驱动：画点/填充/字符 */
#include "bsp_lcd_ui.h"   /* LCD 界面层：仪表盘布局（标题/卡片/大数字）*/
#include "bsp_touch.h"    /* 触摸屏：点屏幕显示坐标 */
#include "app_control.h"

/* ── 任务优先级 ───────────────────────────────────────────────────────────
 * 数字越大优先级越高。控制任务最高（命令要立刻响应），
 * 串口、按键次之，LED 和 DHT11 是周期任务，给低优先级。 */
#define PRIO_CTRL       ( 4U )
#define PRIO_UART       ( 3U )
#define PRIO_KEY        ( 3U )
#define PRIO_DHT11      ( 2U )
#define PRIO_LED        ( 2U )
#define PRIO_LCD        ( 2U )   /* LCD 刷新：2 秒一次，低优先级即可 */

/* ── 任务栈大小（单位：字，4 字节/字）───────────────────────────────────
 * DHT11 任务栈给大一点，因为它调用 DHT11_Read() 有较深的函数嵌套。 */
#define STACK_CTRL      ( 128U )
#define STACK_UART      ( 128U )
#define STACK_KEY       ( 128U )
#define STACK_DHT11     ( 192U )
#define STACK_LED       ( 128U )
#define STACK_LCD       ( 192U )   /* LCD 任务要放字符串缓冲区，栈给大些 */

/* ── 队列长度 ─────────────────────────────────────────────────────────────
 * 命令队列最多缓存 8 个字节。串口一口气发多个字符时不会丢。 */
#define CMD_QUEUE_LEN   ( 8U )

/* ── 命令编码 ─────────────────────────────────────────────────────────────
 * 除了串口的 '1'~'4'、'0'，按键单独用两个“假字符”表示，
 * 这样串口和按键共用一条队列、一套解析逻辑。
 * 用大写字母 'A'/'B'，避开数字命令，不会冲突。 */
#define CMD_KEY1_TOGGLE ( ( uint8_t ) 'A' )   /* K1：灯亮灭翻转 */
#define CMD_KEY2_TOGGLE ( ( uint8_t ) 'B' )   /* K2：蜂鸣器响停翻转 */

/* ── 全局通信对象 ─────────────────────────────────────────────────────────
 * 队列和互斥量在启动时创建一次，之后被多个任务共享，所以定义在文件作用域。 */
static QueueHandle_t  g_cmdQueue   = NULL;   /* 命令队列：生产者=串口/按键，消费者=控制任务 */
static SemaphoreHandle_t g_uartMutex = NULL; /* 串口互斥量：同一时刻只允许一个任务发送 */
static SemaphoreHandle_t g_dataMutex = NULL; /* 数据互斥量：保护温湿度共享变量 */

/* ── DHT11 与 LCD 之间的"共享数据" ───────────────────────────────────────
 * DHT11 任务负责往里写，LCD 任务负责读出来显示。
 * 两个任务各跑各的，同一时刻可能一个在写、一个在读，会读到"半新半旧"的值。
 * 所以用上面的 g_dataMutex 互斥量保护：谁要访问，先上锁，用完解锁。 */
static uint8_t s_hum  = 0U;   /* 最新湿度整数（%RH）*/
static uint8_t s_temp = 0U;   /* 最新温度整数（℃） */
static uint8_t s_dataValid = 0U; /* 1 = 至少成功读过一次，数据有效 */

/* ── LED 自动闪烁的当前颜色（0=红 1=绿 2=蓝），只在 LED 任务里用 ──────── */
static uint8_t s_colorIndex = 0U;

/* ── 屏幕方向切换标志：CTRL 任务收到 'd' 后置 1，LCD 任务看到就重画框架 ──
 *   volatile 防止编译器优化掉（两个任务都会读写它）。 */
static volatile uint8_t s_lcdRedraw = 0U;

/* ── 触摸边沿检测：只在"松开→按下"那一瞬间触发一次命令 ──────────────────
 *   ★ 上一版用 while(IsPressed()) 死等松手：一旦坐标兜底误判"一直按下"，
 *     整个 LCD 任务就卡在循环里，屏幕不再刷新，看起来就是"触摸坏了"。
 *     现在改成边沿触发，不再死等，20ms 轮询一次即可。 */
static uint8_t s_touchPrevPressed = 0U;

/**
  * @brief  点亮指定序号的颜色（先全灭，再只亮一个）
  * @note   和裸机版 app_control.c 里的 LED_ShowColor 逻辑一样，
  *         但这里是 LED 任务专用的副本——因为颜色序号是 LED 任务的私有状态。
  */
static void LED_ShowColor(uint8_t index)
{
    LED_AllOff();               /* 低电平点亮，AllOff 是全置高 */

    switch (index)
    {
        case 0U:  LED_On(LED_R_PIN); break;   /* 红 */
        case 1U:  LED_On(LED_G_PIN); break;   /* 绿 */
        case 2U:  LED_On(LED_B_PIN); break;   /* 蓝 */
        default:  break;
    }
}

/**
  * @brief  【任务 1】LED 自动闪烁：每 500ms 换一种颜色
  * @note   ★ 对比裸机的关键：这里用 vTaskDelay(500) 阻塞自己 500ms，
  *         期间 CPU 会去运行别的任务（空闲任务、串口任务等），不再空转。
  *         裸机版是用 SysTick 计数 + 在主循环里反复判断“时间到了没”。
  */
static void Task_LED(void *argument)
{
    (void)argument;             /* 本任务不用参数，显式声明避免编译警告 */

    LED_ShowColor(s_colorIndex);   /* 上电先亮红 */

    for (;;)
    {
        /* CTRL_IsLedAuto() 查询是否还在自动模式。
         * 一旦串口发了 1/2/0 或按键动了灯，控制层会把自动模式关掉，
         * 这个任务就停下来，把灯的控制权交给那条命令。 */
        if (CTRL_IsLedAuto() != 0U)
        {
            s_colorIndex++;
            if (s_colorIndex >= 3U)
            {
                s_colorIndex = 0U;
            }
            LED_ShowColor(s_colorIndex);
        }

        vTaskDelay(pdMS_TO_TICKS(500U));   /* 睡 500ms，期间让出 CPU */
    }
}

/**
  * @brief  【任务 2】DHT11 温湿度采集与上报：每 2 秒一次
  * @note   ★ 这是最能体现 RTOS 价值的地方：
  *         DHT11_Read() 内部有 20ms 的阻塞（起始信号拉低 20ms）。
  *         裸机时这 20ms 整个主循环停摆；现在只有本任务被卡，
  *         串口任务、按键任务、控制任务照常响应，互不拖累。
  */
static void Task_DHT11(void *argument)
{
    uint8_t hum;
    uint8_t temp;
    char    msg[24];

    (void)argument;

    /* 上电后先等 2 秒，让 DHT11 内部完成初始化（说明书要求） */
    vTaskDelay(pdMS_TO_TICKS(2000U));

    for (;;)
    {
        if (DHT11_Read(&hum, &temp) != 0U)
        {
            /* ★ 先把最新值存进共享变量，供 LCD 任务显示。
             *   上锁→写→解锁，保证 LCD 任务不会读到写了一半的数据。 */
            if (xSemaphoreTake(g_dataMutex, portMAX_DELAY) == pdTRUE)
            {
                s_hum  = hum;
                s_temp = temp;
                s_dataValid = 1U;
                (void)xSemaphoreGive(g_dataMutex);
            }

            /* 手工拼字符串，不用 sprintf（避免拉进庞大的格式化库） */
            msg[0]  = 'H';  msg[1]  = 'U';  msg[2]  = 'M';  msg[3]  = ':';
            msg[4]  = (char)('0' + (hum / 10U));
            msg[5]  = (char)('0' + (hum % 10U));
            msg[6]  = '%';  msg[7]  = 'R';  msg[8]  = 'H';  msg[9]  = ' ';
            msg[10] = 'T';  msg[11] = 'E';  msg[12] = 'M';  msg[13] = 'P';  msg[14] = ':';
            msg[15] = (char)('0' + (temp / 10U));
            msg[16] = (char)('0' + (temp % 10U));
            msg[17] = 'C';  msg[18] = '\r'; msg[19] = '\n';
            msg[20] = '\0';

            /* ★ 发送前先拿互斥量：防止和串口任务的回显字符交叉混在一起 */
            if (xSemaphoreTake(g_uartMutex, portMAX_DELAY) == pdTRUE)
            {
                USART1_SendString(msg);
                (void)xSemaphoreGive(g_uartMutex);
            }
        }

        /* 两次读取至少间隔 2 秒，这是 DHT11 的硬性要求 */
        vTaskDelay(pdMS_TO_TICKS(2000U));
    }
}

/**
  * @brief  【任务 6】LCD 显示任务：把温湿度画到 3.2 寸屏上
  * @note   ★ 职责划分（读懂这个就懂了 RTOS 的好处）：
  *         DHT11 任务只管"读"，把结果放进 s_hum/s_temp；
  *         LCD 任务只管"显示"，每 500ms 取一次快照刷到屏幕上；
  *         "长什么样"全交给 bsp_lcd_ui.c，本任务不含任何画屏细节。
  *         这样以后改界面布局，只动 ui 文件，这里一行都不用改。
  */
static void Task_LCD(void *argument)
{
    uint8_t  hum;
    uint8_t  temp;
    uint8_t  valid;
    uint16_t touchX;
    uint16_t touchY;
    uint16_t rawX;
    uint16_t rawY;
    uint8_t  irq;
    uint8_t  pressed;
    uint16_t refreshCnt;

    (void)argument;

    /* 上电先初始化 LCD 和触摸屏（只做一次） */
    LCD_Init();
    TOUCH_Init();

    /* 画一次仪表盘框架：标题栏 + 两张卡片 + 单位（静态，不重复画）*/
    LCD_UI_Init();
    LCD_UI_ShowDir(LCD_DirIndex);   /* 上电显示当前方向号，方便知道默认方向 */

    refreshCnt = 0U;

    for (;;)
    {
        /* ⓪ 方向切换：CTRL 任务收到串口 'd' 后置位，这里重画整个框架 */
        if (s_lcdRedraw != 0U)
        {
            s_lcdRedraw = 0U;
            s_touchPrevPressed = 0U;
            LCD_UI_Init();                    /* 重画标题栏/卡片/按键（内部会先清屏）*/
            LCD_UI_ShowDir(LCD_DirIndex);     /* 标题栏右上角显示 D:n */
        }

        /* ① 温湿度：25 × 20ms = 500ms 刷一次。
         *   ★ 原来整个循环 500ms 才轮询一次触摸，手指点一下 100~300ms，
         *     大概率整个落在 vTaskDelay(500) 里被漏掉 —— 这才是"摸了没反应"的主因。
         *     现在把节拍拆成 20ms，触摸每次都查，温湿度仍保持 500ms。 */
        refreshCnt++;
        if (refreshCnt >= 25U)
        {
            refreshCnt = 0U;
            hum   = 0U;
            temp  = 0U;
            valid = 0U;
            if (xSemaphoreTake(g_dataMutex, portMAX_DELAY) == pdTRUE)
            {
                hum   = s_hum;
                temp  = s_temp;
                valid = s_dataValid;
                (void)xSemaphoreGive(g_dataMutex);
            }
            LCD_UI_Update(hum, temp, valid);
        }

        /* ② 触摸：20ms 轮询一次 */
        pressed = TOUCH_IsPressed();
        if (pressed != 0U)
        {
            irq = TOUCH_ReadIRQ();                    /* 诊断：PENIRQ 电平 */
            TOUCH_ReadXY(&touchX, &touchY);           /* 映射后的屏幕坐标 */
            TOUCH_ReadRawOnce(&rawX, &rawY);          /* 诊断：原始 ADC 值 */

            /* 只要 SPI 通，点哪都能看到十字（绿=IRQ 确认，红=坐标兜底），
             * 不用非得点中虚拟按键才知道"摸到了没"。 */
            LCD_UI_ShowTouch(touchX, touchY, irq, rawX, rawY);

            /* 只在"松开→按下"的那一瞬间触发一次命令，避免按住时连发 */
            if (s_touchPrevPressed == 0U)
            {
                uint8_t key = LCD_UI_HitTest(touchX, touchY);
                if (key != LCD_UI_KEY_NONE)
                {
                    uint8_t cmd;
                    LCD_UI_DrawKey(key, 1U);   /* 按下高亮，给视觉反馈 */

                    /* 左键=灯翻转，右键=蜂鸣器翻转，复用物理按键的命令 */
                    cmd = (key == LCD_UI_KEY_LED) ? CMD_KEY1_TOGGLE : CMD_KEY2_TOGGLE;
                    (void)xQueueSend(g_cmdQueue, &cmd, 0U);
                    /* ★ 不再 while(IsPressed()) 死等松手 —— 那是卡死 LCD 任务的元凶。
                     *   松手恢复交给下面的边沿检测处理。 */
                }
            }
        }
        else if (s_touchPrevPressed != 0U)
        {
            /* 松手沿：两个键恢复常态（只重画这两个小块，很便宜）*/
            LCD_UI_DrawKey(LCD_UI_KEY_LED,  0U);
            LCD_UI_DrawKey(LCD_UI_KEY_BEEP, 0U);
        }
        s_touchPrevPressed = pressed;

        vTaskDelay(pdMS_TO_TICKS(20U));   /* 20ms 节拍：触摸跟手，温湿度用计数器保持 500ms */
    }
}

/**
  * @brief  【任务 3】串口接收任务：轮询 RXNE，收到字符就发进命令队列
  * @note   ★ 这里演示了 RTOS 的“非阻塞轮询 + 主动让出 CPU”：
  *         没收到数据时 vTaskDelay(5)，把 CPU 让给别的任务，
  *         而不是像裸机那样在 while(1) 里高速空转问“有数据吗”。
  *         5ms 轮询对 115200 波特率足够（一个字节约 87µs）。
  */
static void Task_UART(void *argument)
{
    uint8_t ch;

    (void)argument;

    for (;;)
    {
        if (USART1_ReceiveByte(&ch) != 0U)
        {
            /* 回显：拿互斥量保护，避免和 DHT11 上报的字符交叉 */
            if (xSemaphoreTake(g_uartMutex, portMAX_DELAY) == pdTRUE)
            {
                USART1_SendByte(ch);
                (void)xSemaphoreGive(g_uartMutex);
            }

            /* ★ 只负责“收”，不负责“做”。把命令扔进队列就完事，
             *   由控制任务统一执行——这就是任务解耦。 */
            (void)xQueueSend(g_cmdQueue, &ch, 0U);
        }

        vTaskDelay(pdMS_TO_TICKS(5U));
    }
}

/**
  * @brief  【任务 4】按键扫描任务：检测到按键就往队列发命令
  * @note   KEY_Scan() 内部有消抖和等松手（几十毫秒），在裸机会卡住主循环；
  *         在 RTOS 里这段时间本任务被调用 xQueueSend 阻塞/延时，其他任务照跑。
  */
static void Task_KEY(void *argument)
{
    (void)argument;

    for (;;)
    {
        if (KEY_Scan(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == KEY_PRESSED)
        {
            uint8_t cmd = CMD_KEY1_TOGGLE;
            (void)xQueueSend(g_cmdQueue, &cmd, 0U);
        }

        if (KEY_Scan(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == KEY_PRESSED)
        {
            uint8_t cmd = CMD_KEY2_TOGGLE;
            (void)xQueueSend(g_cmdQueue, &cmd, 0U);
        }

        vTaskDelay(pdMS_TO_TICKS(10U));   /* 10ms 扫一次，本身就是软件消抖 */
    }
}

/**
  * @brief  【任务 5】控制任务：守着命令队列，收到一条就执行一条
  * @note   ★ 这是优先级最高的任务。xQueueReceive 的第二参数是 portMAX_DELAY，
  *         意思是“队列空我就睡，有命令硬件会叫醒我”，不浪费一点 CPU。
  *         所有对 LED/蜂鸣器的实际动作都集中在这里，保证同一时刻只有
  *         一个任务动硬件，不会因为多任务并发导致状态错乱。
  */
static void Task_CTRL(void *argument)
{
    uint8_t cmd;

    (void)argument;

    for (;;)
    {
        if (xQueueReceive(g_cmdQueue, &cmd, portMAX_DELAY) == pdTRUE)
        {
            switch (cmd)
            {
                case '1':  CTRL_LED_On();      break;   /* 三灯全亮，退出自动 */
                case '2':  CTRL_LED_Off();     break;   /* 三灯全灭，退出自动 */
                case '3':  CTRL_BEEP_On();     break;   /* 蜂鸣器响 */
                case '4':  CTRL_BEEP_Off();    break;   /* 蜂鸣器停 */
                case '0':  CTRL_AllStop();     break;   /* 全停 */
                case 'd':  LCD_SetDirection((uint8_t)(LCD_DirIndex + 1U));  /* 切屏幕方向 */
                           s_lcdRedraw = 1U;           /* 通知 LCD 任务重画框架 */
                           break;
                case CMD_KEY1_TOGGLE:  CTRL_LED_Toggle();   break;   /* K1 */
                case CMD_KEY2_TOGGLE:  CTRL_BEEP_Toggle();  break;   /* K2 */
                default:   break;                        /* 未知字符忽略 */
            }
        }
    }
}

/**
  * @brief  启动 FreeRTOS：创建通信对象 → 创建 5 个任务 → 启动调度器
  * @note   调度器启动后，main() 就再也回不来了，CPU 永久交给任务调度。
  */
void APP_FreeRTOS_Start(void)
{
    /* 第一步：创建队列和互斥量。必须在任务使用它们之前创建。 */
    g_cmdQueue   = xQueueCreate(CMD_QUEUE_LEN, sizeof(uint8_t));
    g_uartMutex  = xSemaphoreCreateMutex();
    g_dataMutex  = xSemaphoreCreateMutex();   /* 保护温湿度共享变量 */

    /* configASSERT 会在创建失败时停住，所以这里不必判空 */

    /* 第二步：初始化业务层状态（红灯亮、蜂鸣器静音、开启自动闪烁标志）。
     * 注意：CTRL_Init() 里原本会读 SysTick_GetTick()，在 RTOS 模式下
     * 那个函数返回 xTaskGetTickCount()，所以照样能用。 */
    CTRL_Init();

    /* 第三步：创建 5 个任务。
     * 参数依次：任务函数、任务名、栈大小、任务参数、优先级、任务句柄(不用传NULL) */
    (void)xTaskCreate(Task_CTRL,  "CTRL",  STACK_CTRL,  NULL, PRIO_CTRL,  NULL);
    (void)xTaskCreate(Task_UART,  "UART",  STACK_UART,  NULL, PRIO_UART,  NULL);
    (void)xTaskCreate(Task_KEY,   "KEY",   STACK_KEY,   NULL, PRIO_KEY,   NULL);
    (void)xTaskCreate(Task_LED,   "LED",   STACK_LED,   NULL, PRIO_LED,   NULL);
    (void)xTaskCreate(Task_DHT11, "DHT11", STACK_DHT11, NULL, PRIO_DHT11, NULL);
    (void)xTaskCreate(Task_LCD,   "LCD",   STACK_LCD,   NULL, PRIO_LCD,   NULL);   /* 新增：LCD 显示 + 触摸 */

    /* 第四步：启动调度器。此后永远不返回。 */
    vTaskStartScheduler();

    /* 理论上到不了这里。真到了，说明堆内存不够创建空闲任务，停住排查。 */
    for (;;)
    {
    }
}
