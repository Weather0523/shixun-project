#include "bsp_music.h"
#include "bsp_beep.h"
#include "bsp_delay.h"

/* ============================ 发声参数 ============================
 * 有源蜂鸣器的音高是死的，唯一的"表情"手段是音的长短和疏密。
 * 三档音色宽度，越宽听感越"重"：
 */
#define HIT_POINT     65U    /* 点：普通音符 */
#define HIT_HEAVY    110U    /* 重音：四分音符以上的落点 */
#define HIT_LONG     180U    /* 长划：二分音符，句尾 */
/* 音长最多占本拍的 60%，剩下 40% 必须留给静默，否则相邻的点又糊成一片长鸣 */

/* ============================ 节奏表 ==============================
 * beat  该拍的总时长（ms），发声与静默加起来等于它
 * hits  本拍怎么敲：0=休止  1=点  2=重音  3=长划
 *
 * 表由 RTTTL 指令串换算生成，四分音符 550ms：
 *   32 分 69 / 16 分 138 / 附点 16 分 206 / 8 分 275 /
 *   附点 8 分 412 / 4 分 550 / 2 分 1100
 * 共 62 个单元，其中 12 个休止，全长约 16.6 秒。
 *
 * 想换曲子：按简谱把每拍的时值填进 beat、按位置标 hits 即可，长度由 sizeof 自适应。
 * 想改速度：所有 beat 乘同一个系数（0.85 更快，1.15 更慢），比例不变。
 */
typedef struct
{
    uint16_t beat;
    uint8_t  hits;
} RhythmStep;

static const RhythmStep s_axelf[] =
{
    /* 第一句：低音起手，一路往上冲，落到二分音符长音后喘一口气 */
    {   69, 0 }, {  275, 1 }, {  275, 0 }, {  206, 1 },
    {  275, 0 }, {  138, 1 }, {  138, 0 }, {  138, 1 },
    {  275, 1 }, {  275, 1 }, {  275, 1 }, {  275, 1 },
    {  275, 0 }, {  206, 1 }, {  275, 0 }, {  138, 1 },
    {  138, 0 }, {  138, 1 }, {  275, 1 }, {  275, 1 },
    {  275, 1 }, {  275, 1 }, {  275, 1 }, {  275, 1 },
    {  138, 1 }, {  138, 1 }, {  138, 0 }, {  138, 1 },
    {  275, 1 }, {  275, 1 }, { 1100, 3 }, {  550, 0 },

    /* 第二句：同样的骨架，中段加花，尾句同样落在长音上 */
    {  138, 1 }, {  275, 1 }, {  275, 1 }, {  275, 1 },
    {  550, 2 }, {  412, 1 }, {  138, 1 }, {  138, 0 },
    {  138, 1 }, {  275, 1 }, {  275, 1 }, {  275, 1 },
    {  550, 2 }, {  412, 1 }, {  138, 1 }, {  138, 0 },
    {  138, 1 }, {  275, 1 }, {  275, 1 }, {  275, 1 },
    {  275, 1 }, {  275, 1 }, {  275, 1 }, {  138, 1 },
    {  138, 1 }, {  138, 0 }, {  138, 1 }, {  275, 1 },
    {  275, 1 }, { 1100, 3 }
};

/**
  * @brief  可中断的延时，每 5ms 检查一次 K2
  * @param  ms: 需要延时的总时长
  * @retval 1: 正常走完   0: 检测到 K2 按下，提前结束
  * @note   连续两次采样都为按下才判定，抗干扰；判定后立即静音返回。
  */
static uint8_t Music_Wait(uint32_t ms)
{
    uint8_t hit = 0;

    while (ms > 0U)
    {
        uint32_t step = (ms > 5U) ? 5U : ms;

        Delay_ms(step);
        ms -= step;

        if (KEY_IsPressed(MUSIC_ABORT_KEY_PORT, MUSIC_ABORT_KEY_PIN))
        {
            hit++;
            if (hit >= 2U)
            {
                BEEP_OFF();
                return 0U;
            }
        }
        else
        {
            hit = 0U;
        }
    }

    return 1U;
}

/**
  * @brief  按"点 + 静默"的方式敲一下，并把本拍剩下的时间空出来
  * @param  beat: 本拍总时长   hits: 1=点 2=重音 3=长划
  * @retval 1: 正常   0: 被 K2 打断
  */
static uint8_t Music_Hit(uint32_t beat, uint8_t hits)
{
    uint32_t on;
    uint32_t rest;

    if (hits == 3U)      on = HIT_LONG;
    else if (hits == 2U) on = HIT_HEAVY;
    else                 on = HIT_POINT;

    /* 极短的拍（如 32 分 69ms）容不下整段音长，按拍长比例压缩，
       保证至少留四成静默，否则相邻的点会连成一片长鸣 */
    if (on * 10U > beat * 6U)
    {
        on = (beat * 6U) / 10U;
    }

    BEEP_ON();
    if (Music_Wait(on) == 0U)
    {
        return 0U;
    }

    BEEP_OFF();

    rest = (beat > on) ? (beat - on) : 0U;
    if (rest > 0U)
    {
        if (Music_Wait(rest) == 0U)
        {
            return 0U;
        }
    }

    return 1U;
}

/**
  * @brief  用蜂鸣器演奏《Axel F》主题段
  * @retval 1: 全部播完   0: 中途被 K2 打断
  */
uint8_t MUSIC_Play(void)
{
    uint16_t i;
    uint16_t count = (uint16_t)(sizeof(s_axelf) / sizeof(s_axelf[0]));

    for (i = 0; i < count; i++)
    {
        if (s_axelf[i].hits == 0U)
        {
            /* 休止：静默走完本拍 */
            BEEP_OFF();
            if (Music_Wait(s_axelf[i].beat) == 0U)
            {
                return 0U;
            }
        }
        else
        {
            if (Music_Hit(s_axelf[i].beat, s_axelf[i].hits) == 0U)
            {
                return 0U;
            }
        }
    }

    return 1U;
}
