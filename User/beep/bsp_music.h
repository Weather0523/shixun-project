#ifndef __BSP_MUSIC_H
#define __BSP_MUSIC_H

#include "stm32f10x.h"
#include "bsp_key.h"

/* 曲目：《Axel F》（Harold Faltermeyer，电影《比弗利山警探》主题曲）
 *
 * 板载是有源蜂鸣器，音高被内部振荡电路固定在 2.7kHz 左右，给什么电压都一样，
 * 所以只能还原"节奏"，不能还原"旋律"。
 *
 * 打法：摩尔斯电码式 —— 每个音都收成短促的"点"，节奏靠点与点之间的静默长短表达。
 * 这一点是关键：早先的写法让音长随时值增长（长音要连续响 700ms 以上），
 * 2.7kHz 长鸣非常刺耳，而且把节奏的颗粒感抹平了，听起来像噪音而不是音乐。
 *
 * 时值来源：RTTTL 指令串（四分音符 550ms），
 *           8 分 = 275ms，16 分 = 138ms，附点 ×1.5，2 分 = 1100ms，32 分 = 69ms。
 */

/* 播放期间每 5ms 检查一次 K2，按下即中断（用于"K2 停止演奏"） */
#define MUSIC_ABORT_KEY_PORT   KEY2_GPIO_PORT
#define MUSIC_ABORT_KEY_PIN    KEY2_GPIO_PIN

/* 返回值：1 = 完整播完；0 = 被 K2 打断 */
uint8_t MUSIC_Play(void);

#endif /* __BSP_MUSIC_H */
