#ifndef __BSP_MPU6050_H
#define __BSP_MPU6050_H

/* ============================================================================
 * 文件：bsp_mpu6050.h
 * 作用：GY-521 模块（MPU6050 六轴传感器）的引脚定义 + 对外接口
 *
 * ── GY-521 是什么 ──────────────────────────────────────────────────────────
 *   一块蓝色小板，核心芯片 MPU6050：
 *     · 三轴加速度计：测"重力往哪边拉 / 有没有晃动"（单位 g）
 *     · 三轴陀螺仪  ：测"转得多快"（单位 °/s）
 *     · 自带温度计
 *   步数就靠加速度计算：人每迈一步，身体上下颠一下，合加速度会出现一个
 *   超过 1g 的小尖峰 —— 数尖峰个数就是步数（芯片本身不输出步数）。
 *
 * ── 接线（2026-12-21 用户指定用 PC6/PC7，离排针近）────────────────────────
 *   GY-521 引脚      接 STM32 指南者        说明
 *   VCC             3V3                    模块自带稳压，3.3V 最稳
 *   GND             GND                    共地
 *   SCL (时钟)      PC6                    主机给时钟节奏
 *   SDA (数据)      PC7                    双向数据线
 *   AD0             GND                    地址选择脚：接地 = 0x68
 *   INT             不接                    数据就绪中断，这里用轮询
 *   XDA / XCL       不接                    扩展磁力计才用
 *
 *   ★ 为什么不用硬件 I2C？
 *     STM32F103 的 I2C1 硬件引脚是 PB6/PB7（或重映射到 PB8/PB9），
 *     I2C2 是 PB10/PB11 —— PC6/PC7 上没有 I2C 硬件功能。
 *     所以这里用"软件模拟 I2C"（和触摸屏 XPT2046 那套思路一样）：
 *     把 PC6/PC7 当普通 IO，程序自己一拍一拍地翻转时钟、收发数据位。
 *     好处：引脚随便挑（就是 PC6/PC7），不跟板上 EEPROM 抢 PB6/PB7。
 *   ★ 上拉电阻：GY-521 模块板上 SCL/SDA 已经焊了上拉电阻，直接接即可；
 *     若读到 0xFF / WHO_AM_I 对不上，先用万用表确认 SCL/SDA 空闲是否为 3.3V。
 *   ★ 线尽量短（< 20cm），太长电容大、时钟沿变圆，容易读错。
 * ==========================================================================*/

#include "stm32f10x.h"

/* 引脚：PC6 = SCL，PC7 = SDA（改引脚只改这 6 行）*/
#define MPU_SCL_PORT      GPIOC
#define MPU_SCL_PIN       GPIO_Pin_6
#define MPU_SDA_PORT      GPIOC
#define MPU_SDA_PIN       GPIO_Pin_7

/* MPU6050 的 7 位从机地址：AD0 接 GND 时为 0x68（0xD0=写、0xD1=读）*/
#define MPU6050_ADDR      ( 0x68U )

/* 模块上电后至少等 30ms 稳定 */
#define MPU6050_POWERUP_MS  ( 30U )

/**
  * @brief  初始化 GY-521：配 PC6/PC7 → 读 WHO_AM_I 确认在线 → 唤醒芯片、设采样率
  * @retval 0 = 成功；1 = 失败（没应答 / 识别码不对）
  * @note   失败最常见原因：接线错、VCC 没接 3.3V、AD0 悬空（地址可能变 0x69）。
  *         失败原因可用 MPU6050_GetDiag()/MPU6050_GetWhoAmI() 取出来显示。
  *         可以反复调用（上电慢/接触不良时上层每秒重试）。
  */
uint8_t MPU6050_Init(void);

/* 初始化诊断码：告诉上层"卡在哪一步"，界面直接显示出来方便排错 */
#define MPU_DIAG_OK        ( 0U )
#define MPU_DIAG_NACK      ( 1U )   /* 地址发出去没人应答：没供电/SCL SDA 接反或没接 */
#define MPU_DIAG_BADID     ( 2U )   /* 有应答但 WHO_AM_I 不是已知型号，看 GetWhoAmI() */
#define MPU_DIAG_WRITEFAIL ( 3U )   /* 读得到 ID，但写寄存器失败（总线接触不良） */

/** @brief 最近一次 MPU6050_Init() 的诊断码（见上面 MPU_DIAG_xxx） */
uint8_t MPU6050_GetDiag(void);

/** @brief 最近一次读到 WHO_AM_I(0x75) 的原始值；NACK 时返回 0x00 */
uint8_t MPU6050_GetWhoAmI(void);

/** @brief 初始化前测到的总线空闲电平：bit1 = SCL(PC6)，bit0 = SDA(PC7)，1=高 0=低
  * @note  两根线空闲都该是 1（上拉电阻拉高）。若读到 0，说明线被拉死/模块没供电/
  *        GND 没接，模块上的上拉电阻没起作用。
  */
uint8_t MPU6050_GetIdleLevel(void);

/**
  * @brief  读三轴加速度（原始值，±2g 量程下 1g ≈ 16384）
  * @param  ax/ay/az : 输出 X/Y/Z 三轴加速度
  * @retval 0 = 成功；1 = I2C 没应答
  */
uint8_t MPU6050_ReadAccel(int16_t *ax, int16_t *ay, int16_t *az);

/**
  * @brief  读三轴角速度 + 芯片温度（做姿态/播报时可选，步数不用它）
  * @param  gx/gy/gz : 输出角速度原始值（±250°/s 量程下 131 LSB = 1°/s）
  * @param  temp_raw : 温度原始值（换算：℃ = temp_raw / 340 + 36.53）
  */
uint8_t MPU6050_ReadGyro(int16_t *gx, int16_t *gy, int16_t *gz, int16_t *temp_raw);

/**
  * @brief  步数算法：喂一次当前加速度，返回这次是否迈了一步
  * @param  ax/ay/az : 刚读到的加速度原始值
  * @param  nowMs    : 当前毫秒时间（任务里传 xTaskGetTickCount()）
  * @retval 1 = 刚刚计了一步；0 = 没计
  * @note   算法（三步）：①算三轴合矢量长度 → 找出人体"上下颠"的强度；
  *         ②静立时合矢量≈1g，迈步时出现 >1g 的尖峰；
  *         ③上升沿超过阈值就 +1，回落低于阈值后才允许下一次，
  *           且两次间隔至少 250ms（防手抖/连击）。想调灵敏度看 .c 里两个阈值宏。
  */
uint8_t MPU6050_StepUpdate(int16_t ax, int16_t ay, int16_t az, uint32_t nowMs);

/** @brief 取当前累计步数（从 0 开始，最多 65535） */
uint16_t MPU6050_GetSteps(void);

/** @brief 步数清零（重新开始计数） */
void MPU6050_ResetSteps(void);

/** @brief 诊断：取最近一次算出的合加速度幅值（1g ≈ 8192），没数时看它动不动 */
int16_t MPU6050_GetLastMag(void);

#endif /* __BSP_MPU6050_H */
