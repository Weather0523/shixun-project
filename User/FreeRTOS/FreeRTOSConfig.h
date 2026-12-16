#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

/* ============================================================================
 * 文件：FreeRTOSConfig.h
 * 作用：FreeRTOS 内核的“配置总表”——所有功能开关、时钟、内存大小都在这里
 *
 * ── 为什么需要这个文件 ──────────────────────────────────────────────────
 *   FreeRTOS 为了能跑在从 8 位单片机到 32 位处理器的各种芯片上，内核代码
 *   写成了“可裁剪”的：你用哪些功能，就在头文件里把对应开关打开，不用的
 *   功能编译时直接丢掉，不占 Flash 和 RAM。这个文件就是那份“点菜单”。
 *
 * ── 必改的三处（换芯片/换主频时）────────────────────────────────────────
 *   ① configCPU_CLOCK_HZ   CPU 主频，本板 72MHz
 *   ② configTICK_RATE_HZ   系统节拍频率，1000 = 1ms 一次，和原来的 1ms 心跳一致
 *   ③ configTOTAL_HEAP_SIZE 内核动态内存池，任务栈和队列都从这里分
 * ==========================================================================*/

/* 主频：野火指南者 STM32F103VET6，SystemInit() 把系统时钟设成 72MHz */
#define configCPU_CLOCK_HZ              ( 72000000UL )

/* 系统节拍：每秒 1000 次（1ms）。
 * 原来的 SysTick 心跳也是 1ms，所以 vTaskDelay(500) 正好是 500ms。 */
#define configTICK_RATE_HZ              ( 1000U )

/* 优先级级数：数值越大优先级越高。5 级对 4 个任务够用，级数越多内核开销略大 */
#define configMAX_PRIORITIES            ( 5U )

/* 最小任务栈，单位是“字”（word，Cortex-M3 上是 4 字节）。
 * 128 字 = 512 字节，对只做简单逻辑的任务足够。 */
#define configMINIMAL_STACK_SIZE        ( ( uint16_t ) 128 )

/* 总堆大小：任务栈、队列、互斥量都从这里动态分配。
 * F103VET6 有 64KB RAM，给内核 10KB 很宽裕，剩下 54KB 给程序自身。 */
#define configTOTAL_HEAP_SIZE           ( ( size_t ) ( 10 * 1024 ) )

/* 任务名字最长字符数（调试时可看到任务名） */
#define configMAX_TASK_NAME_LEN         ( 16 )

/* 打开抢占式调度：高优先级任务就绪时能立刻打断低优先级任务 —— RTOS 的核心 */
#define configUSE_PREEMPTION            1

/* 时间片轮转：同优先级任务轮流运行，1=开启 */
#define configUSE_TIME_SLICING          1

/* 空闲任务是否让出 CPU 给同优先级的其他任务 */
#define configIDLE_SHOULD_YIELD         1

/* ── 必填的开关宏（V10 强制要求显式写 0 或 1，漏了会 #error）──────────── */
#define configUSE_IDLE_HOOK              0   /* 空闲钩子：不用 */
#define configUSE_TICK_HOOK              0   /* 节拍钩子：不用 */
#define configCHECK_FOR_STACK_OVERFLOW  0   /* 栈溢出检测：关（开了需要提供钩子函数） */
#define configUSE_MALLOC_FAILED_HOOK    0   /* 内存分配失败钩子：关 */
#define configUSE_DAEMON_TASK_STARTUP_HOOK 0

/* 需要的通信机制：队列（传命令）、互斥量（保护串口发送）、二值信号量预留 */
#define configUSE_QUEUE_SETS            0
#define configUSE_MUTEXES               1
#define configUSE_RECURSIVE_MUTEXES     0
#define configUSE_COUNTING_SEMAPHORES   0
#define configUSE_APPLICATION_TASK_TAG  0

/* 内存分配方式：1=动态（heap_4.c 提供 pvPortMalloc/vPortFree） */
#define configSUPPORT_STATIC_ALLOCATION 0
#define configSUPPORT_DYNAMIC_ALLOCATION 1

/* 软件定时器：不用，关掉省代码 */
#define configUSE_TIMERS                0

/* 是否用 16 位节拍计数：0=用 32 位（定时范围大，不会 65ms 就溢出） */
#define configUSE_16_BIT_TICKS          0

/* 协程（已淘汰的老机制），关掉 */
#define configUSE_CO_ROUTINES           0
#define configMAX_CO_ROUTINE_PRIORITIES 1

/* ── Cortex-M3 中断优先级设置 ────────────────────────────────────────────
 * STM32 把中断优先级寄存器 8 位中的高 4 位有效（0~15，越小越高）。
 * FreeRTOS 要求：
 *   configLIBRARY_LOWEST_INTERRUPT_PRIORITY      = 最低优先级(15)，给内核自己的中断
 *   configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY = 5，高于它的中断不能调用 RTOS API
 * 本工程只有 EXTI 外部中断，且中断里只发队列（用 FromISR 版本），5 是安全值。 */
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY         15U
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY    5U

/* 上面两个值是“库级”优先级（0~15），port.c 需要的是移到寄存器高 4 位后的值。
 * ★ 这里必须写成算好的字面常量，不能用 (x << 4) 这种表达式：
 *   port.c 的汇编代码里有 `mov r0, #configMAX_SYSCALL_INTERRUPT_PRIORITY`，
 *   汇编器不认识 C 头文件里的 configPRIO_BITS，会报 A1586E 操作数错误。
 * 算法：STM32F103 用 4 位优先级，数值要左移 (8-4)=4 位：
 *   15 << 4 = 240 = 0xF0    5 << 4 = 80 = 0x50 */
#define configKERNEL_INTERRUPT_PRIORITY         ( 0xF0 )
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    ( 0x50 )

/* ── 把内核的三个处理函数映射到启动文件的向量名 ───────────────────────
 * 启动文件 startup_stm32f10x_hd.s 的向量表里写的是 SVC_Handler /
 * PendSV_Handler / SysTick_Handler。而 port.c 里函数叫 vPortSVCHandler /
 * xPortPendSVHandler / xPortSysTickHandler。这三行 #define 把名字对上，
 * 让芯片发生对应异常时跳进 FreeRTOS 内核。
 * ★ 正因如此，原来的 bsp_systick.c 里的 SysTick_Handler 必须屏蔽掉，
 *   否则两个同名强定义会链接报错——这在 app_mode.h 的条件编译里处理。 */
#define vPortSVCHandler        SVC_Handler
#define xPortPendSVHandler     PendSV_Handler
#define xPortSysTickHandler    SysTick_Handler

/* ── 需要用到的 API，逐个打开 ────────────────────────────────────────────
 * FreeRTOS 默认把很多函数“藏起来”，要用哪个就 #define INCLUDE_xxx 为 1，
 * 不用的函数不编进固件，省 Flash。 */
#define INCLUDE_vTaskDelay              1
#define INCLUDE_vTaskDelayUntil         1
#define INCLUDE_xTaskGetTickCount       1
#define INCLUDE_xTaskGetSchedulerState  1
#define INCLUDE_vTaskSuspend            1
#define INCLUDE_xQueueReceive           1
#define INCLUDE_xQueueSend              1
#define INCLUDE_xSemaphoreTake          1
#define INCLUDE_xSemaphoreGive          1

/* 断言：开发期打开，能抓出“队列长度写 0”“在中断里调了非 FromISR API”等错误。
 * configASSERT 失败时停在这里死循环，看调用栈就知道哪里出错。 */
#define configASSERT( x ) if ( ( x ) == 0 ) { taskDISABLE_INTERRUPTS(); for ( ;; ); }

#endif /* FREERTOS_CONFIG_H */
