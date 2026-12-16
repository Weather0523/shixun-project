#ifndef __APP_FREERTOS_H
#define __APP_FREERTOS_H

/* ============================================================================
 * 文件：app_freertos.h
 * 作用：FreeRTOS 版本的“总入口”声明
 *
 * main.c 只认一个函数 APP_FreeRTOS_Start()：
 *   它负责创建全部任务、队列、互斥量，然后启动调度器。
 *   调度器一启动就再也不返回（CPU 交给任务），所以 main 不会走到结尾。
 * ==========================================================================*/

void APP_FreeRTOS_Start(void);

#endif /* __APP_FREERTOS_H */
