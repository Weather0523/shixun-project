#include "stm32f10x.h"
#include "bsp_key.h"
#include "bsp_beep.h"
#include "bsp_delay.h"
#include "bsp_music.h"

/* 三声提示音的时值：短 = 100ms，长 = 400ms，声与声之间 150ms */
#define BEEP_T_SHORT      100U
#define BEEP_T_LONG       400U
#define BEEP_T_GAP        150U

/* K2 三声的顺序：长-短-长（空闲时按 K2 播放） */
static const uint16_t s_alarm_seq[3] = { BEEP_T_LONG, BEEP_T_SHORT, BEEP_T_LONG };

/**
  * @brief  播放三声提示音（阻塞，约 1 秒）
  */
static void Beep_PlayAlarm(void)
{
    uint8_t i;

    for (i = 0; i < 3U; i++)
    {
        BEEP_Sound(s_alarm_seq[i]);
        Delay_ms(BEEP_T_GAP);
    }
}

/**
  * @brief  等 K2 松手，最多等 2 秒
  * @note   打断演奏后 K2 通常还按着；如果不把"松手"这件事消化掉，返回主循环会被
  *         KEY_Scan 判成一次新的按下，又去播三声。而演奏中 K2 只负责停止，
  *         所以这里必须等松手，且松手后不再发声。
  */
static void Wait_K2_Release(void)
{
    uint16_t n = 0;

    while (KEY_IsPressed(KEY2_GPIO_PORT, KEY2_GPIO_PIN) && n < 400U)
    {
        Delay_ms(5);
        n++;
    }
}

/**
  * @brief  主函数
  * @note   K1(PA0)  ：用"长短"演奏《Axel F》，约 14.5 秒
  *         K2(PC13) ：空闲时按 → 三声"长-短-长"
  *         K2 在演奏期间只有一个作用：立即停止演奏，且停止后不发声。
  */
int main(void)
{
    BEEP_GPIO_Config();
    KEY_GPIO_Config();

    while (1)
    {
        if (KEY_Scan(KEY1_GPIO_PORT, KEY1_GPIO_PIN) == KEY_PRESSED)
        {
            /* 演奏中按 K2 只停止，不播三声；这里只把按键松手处理掉 */
            if (MUSIC_Play() == 0U)
            {
                Wait_K2_Release();
            }

            Delay_ms(300);
        }
        else if (KEY_Scan(KEY2_GPIO_PORT, KEY2_GPIO_PIN) == KEY_PRESSED)
        {
            Beep_PlayAlarm();
            Delay_ms(300);
        }
    }
}

/*********************************************END OF FILE**********************/
