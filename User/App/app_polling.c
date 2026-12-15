#include "app_mode.h"

/* ============================================================================
 * 文件：app_polling.c
 * 作用：【循环模式 / 轮询】—— 之前一直用的那种方式
 *
 * ── 什么叫“轮询（循环检测）” ────────────────────────────────────────────
 * CPU 在 while(1) 死循环里，一遍又一遍主动去问按键：
 *   “K1 按下了吗？”“K2 按下了吗？”——没按就再问一遍，一直问下去。
 *
 * 比喻：你站在门口，每隔一秒探头看一次“快递来了没？”。
 *       人（CPU）一直忙着跑去看，没来也得跑，比较费。
 *
 * 这个文件只有当 app_mode.h 里 APP_MODE = APP_MODE_POLLING 时才会被编译。
 * 默认选的是中断模式，所以这份代码默认不参与编译。
 * ==========================================================================*/

/* 只有选了循环模式，下面这些代码才会真正参与编译。
 * #if 是“条件编译”：条件不成立时，#if 到 #endif 之间的内容编译器直接跳过。 */
#if (APP_MODE == APP_MODE_POLLING)

#include "stm32f10x.h"
#include "bsp_key.h"
#include "bsp_led.h"
#include "bsp_beep.h"
#include "bsp_usart.h"
#include "app_control.h"

/**
  * @brief  循环模式的初始化：按键引脚配成输入即可
  * @note   时钟和 GPIO 模式在 KEY_GPIO_Config() 里已经由 main.c 调过一次，
  *         这里再调一次是为了让这个文件“自己能独立看懂、独立工作”。
  *         重复配置同样的寄存器没有副作用。
  */
void APP_Key_Init(void)
{
    KEY_GPIO_Config();     /* PA0 / PC13 配成浮空输入 */
}

/**
  * @brief  循环模式的主流程：永不退出的死循环，反复扫描两个按键
  * @note   KEY_Scan 内部会消抖并等松手，所以按一次只返回一次 KEY_PRESSED。
  */
void APP_MainLoop(void)
{
    while (1)
    {
        /* K1：按一次，LED 亮变灭、灭变亮（和串口 '1'/'2' 是同一套动作） */
        if (KEY_Scan(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == KEY_PRESSED)
        {
            CTRL_LED_Toggle();
        }

        /* K2：按一次，蜂鸣器响变停、停变响（和串口 '3'/'4' 是同一套动作） */
        if (KEY_Scan(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == KEY_PRESSED)
        {
            CTRL_BEEP_Toggle();
        }

        /* 自动闪烁 + 串口命令：和中断模式调用的是同一个函数，功能完全一致。
         * 轮询方式查询串口，不占中断。 */
        CTRL_Task();
    }
}

#endif /* (APP_MODE == APP_MODE_POLLING) */
