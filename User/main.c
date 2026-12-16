/* ============================================================================
 * 工程：按键控制 LED 与蜂鸣器（野火 F103 指南者 / STM32F103VET6）
 * 文件：main.c
 *
 * ── 干什么 ──────────────────────────────────────────────────────────────
 *   上电：LED 用 SysTick 定时器每 500ms 自动换色，红→绿→蓝→红→绿→蓝……
 *   串口发字符（115200 8N1，发一个字符即可，不用回车）：
 *       1 = 三灯全亮   2 = 三灯全灭
 *       3 = 蜂鸣器响   4 = 蜂鸣器停
 *       0 = 全停（灯灭+蜂鸣器停+停止自动闪烁）
 *   K1（PA0）：灯的亮/灭翻转（等效于交替发 1、2）
 *   K2（PC13）：蜂鸣器响/停翻转（等效于交替发 3、4）
 *   想恢复自动闪烁：按 RESET
 *
 * ── 本工程的核心：同一功能，两种方式对比 ──────────────────────────────
 *   【中断模式】按键按下触发外部中断，CPU 被打断去处理 —— 本次默认
 *   【循环模式】while(1) 里反复扫描按键（轮询）        —— 对比用
 *
 *   用哪种，只改 app_mode.h 里的 APP_MODE 一个宏，不用动这个文件。
 *   两个模式互斥：编译器在编译时就只保留选中的那份，不会同时生效。
 *
 * ── main.c 变得很短 ────────────────────────────────────────────────────
 *   具体怎么检测按键、怎么翻转 LED/蜂鸣器，都挪到 App 分组的两个文件里了。
 *   main() 只负责：① 初始化硬件 ② 把控制权交给选中的模式。
 * ==========================================================================*/

#include "stm32f10x.h"    /* 芯片寄存器定义、库函数声明 */
#include "bsp_key.h"      /* 按键：KEY_GPIO_Config                       */
#include "bsp_beep.h"     /* 蜂鸣器：BEEP_GPIO_Config / BEEP_OFF         */
#include "bsp_led.h"      /* LED：LED_GPIO_Config / LED_AllOff           */
#include "bsp_usart.h"    /* 串口：USART1_Config / USART1_SendString     */
#include "bsp_systick.h"  /* SysTick：SysTick_Init，1ms 定时器心跳       */
#include "bsp_dht11.h"    /* DHT11：PE6 单总线温湿度传感器                */
#include "app_mode.h"     /* 模式总开关 + APP_Key_Init / APP_MainLoop     */
#include "app_control.h"  /* 业务逻辑：LED 自动闪烁 + 串口命令 + 按键动作 */
#include "app_freertos.h" /* FreeRTOS 模式总入口：APP_FreeRTOS_Start       */

/**
  * @brief  主函数，程序从这里开始执行
  */
int main(void)
{
    /* ── 第一步：初始化三个外设的 GPIO ──────────────────────────────────
     * 不管选哪种模式，引脚的基本配置都要做：
     *   PA8         -> 推挽输出（蜂鸣器）
     *   PB5/PB0/PB1 -> 推挽输出（LED）
     *   PA0/PC13    -> 输入（按键；中断模式还会在此基础上挂到 EXTI） */
    BEEP_GPIO_Config();
    LED_GPIO_Config();
    KEY_GPIO_Config();
    DHT11_GPIO_Config();  /* PE6 开漏输出 + 启动 DWT 微秒计数器 */

    /* ── 第一步（续）：启动 SysTick 1ms 定时器心跳 ──────────────────────
     * 裸机模式：配置 SysTick 做 1ms 心跳，CTRL_Init() 靠它计时。
     * FreeRTOS 模式：这里不配置——SysTick 由内核在启动调度器时接管，
     *                重复配置会打乱 RTOS 的节拍。函数内部已用宏处理。 */
    SysTick_Init();

    /* ── 第二步：按选中的模式做进一步初始化 ────────────────────────────
     * 循环模式：这里只是重复确认按键为输入（无额外动作）
     * 中断模式：这里配置 EXTI + NVIC，把按键接到中断控制器上
     * FreeRTOS 模式：按键由 Task_KEY 任务轮询扫描，EXTI 中断不用，
     *                所以 APP_Key_Init() 在 FreeRTOS 下不调用。 */
#if (APP_USE_FREERTOS != 0)
    /* FreeRTOS 模式：状态初始化（红灯亮、蜂鸣器静音、开自动闪烁标志）
     * 放到 APP_FreeRTOS_Start() 里做，和任务创建挨在一起更集中。 */
#else
    /* 裸机模式：上电初始状态——红灯亮并开始自动红绿蓝轮换、蜂鸣器静音。
     * 想恢复这个初始状态，随时按 RESET 即可。 */
    CTRL_Init();
    APP_Key_Init();
#endif

    /* ── 第三步：初始化串口，并主动发一段文字给电脑 ─────────────────────
     * 每次按 RESET 键，程序都从 main 开头重新跑一遍，所以这句话会再发一次。
     * 电脑端串口助手设成 115200、8N1，就能看到这行字。 */
    USART1_Config();
    USART1_SendString("\r\nREADY 115200 8N1 | CMD: 1=LED on 2=LED off 3=BEEP on 4=BEEP off 0=ALL stop\r\n");

    /* ── 第四步：进入选中模式的主流程 ──────────────────────────────────
     * 循环模式：函数内部是 while(1)，不停扫按键，永不返回
     * 中断模式：函数内部是 while(1) 空转，按键由中断服务函数处理，永不返回
     * 两种模式的主循环里都加了串口轮询回显，所以回显不受模式影响。 */
#if (APP_USE_FREERTOS != 0)
    /* FreeRTOS 模式：创建 5 个任务并启动调度器，之后永不返回。 */
    APP_FreeRTOS_Start();
#else
    /* 裸机模式：进入中断版或循环版的主循环，永不返回。 */
    APP_MainLoop();
#endif

    /* 注意：这里故意不写 return 0。
       上面两个函数内部都是死循环，永远回不到这里；
       真写了 return，ARMCC 会报 #111-D: statement is unreachable 警告。 */
}
