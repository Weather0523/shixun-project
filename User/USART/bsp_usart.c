#include "bsp_usart.h"

/* ============================================================================
 * 文件：bsp_usart.c
 * 作用：串口 USART1 的具体实现
 *
 * ── 本文件实现的三件事 ────────────────────────────────────────────────────
 *   1. USART1_Config()       初始化：开时钟、配引脚、设参数、使能串口
 *   2. USART1_SendString()   复位后主动发一段文字给电脑
 *   3. USART1_ReceiveByte()  主循环里反复调用，收到一个字节就交给业务层
 *                            （回显和命令解析在 app_control.c 里做）
 *
 * ── 关于“轮询”和“不用定时器/中断” ───────────────────────────────────────
 *   接收用的是“查询标志位”的办法：主循环一遍遍问“收到数据了吗？”，
 *   收到了就处理。既不用定时器，也不用串口中断，符合你之前的要求。
 *   这和按键的中断模式不冲突——按键照常走它自己的中断，串口在主循环查。
 * ==========================================================================*/

/**
  * @brief  初始化 USART1
  * @note   四步：开时钟 -> 配 TX/RX 引脚模式 -> 设串口参数 -> 使能串口
  */
void USART1_Config(void)
{
    GPIO_InitTypeDef GPIO_InitStructure;
    USART_InitTypeDef USART_InitStructure;

    /* 第一步：开时钟。STM32 的外设默认都是“断电”的，用谁就给谁开时钟。
     * 这里开两个：GPIOA（因为 TX/RX 在 PA9/PA10）和 USART1 本身。 */
    RCC_APB2PeriphClockCmd(USART1_GPIO_CLK | USART1_CLK, ENABLE);

    /* 第二步：配置 PA9 为 TX —— 复用推挽输出（AF_PP）。
     * “复用”表示这个引脚不归普通 GPIO 管，而是交给串口外设用。
     * 发送引脚要能主动输出电压，所以用推挽输出。 */
    GPIO_InitStructure.GPIO_Pin   = USART1_TX_PIN;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;      /* 复用推挽输出 */
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(USART1_GPIO_PORT, &GPIO_InitStructure);

    /* 配置 PA10 为 RX —— 浮空输入（IN_FLOATING）。
     * 接收引脚只负责“听”，不主动输出，所以用输入模式。
     * 板载 CH340 已经把电平处理好，这里浮空输入即可。 */
    GPIO_InitStructure.GPIO_Pin  = USART1_RX_PIN;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING; /* 浮空输入 */
    GPIO_Init(USART1_GPIO_PORT, &GPIO_InitStructure);

    /* 第三步：设置串口参数（8N1 + 115200 + 收发都开 + 无硬件流控） */
    USART_InitStructure.USART_BaudRate            = USART1_BAUDRATE;              /* 波特率 */
    USART_InitStructure.USART_WordLength          = USART_WordLength_8b;          /* 8 数据位 */
    USART_InitStructure.USART_StopBits            = USART_StopBits_1;             /* 1 停止位 */
    USART_InitStructure.USART_Parity              = USART_Parity_No;              /* 无校验位 */
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;/* 无流控 */
    USART_InitStructure.USART_Mode                = USART_Mode_Rx | USART_Mode_Tx; /* 收+发都使能 */
    USART_Init(USART1, &USART_InitStructure);

    /* 第四步：使能串口。配完参数后必须调用这句，串口才开始工作。 */
    USART_Cmd(USART1, ENABLE);
}

/**
  * @brief  发送一个字节
  * @param  byte 要发送的字节
  * @note   USART_FLAG_TXE = 1 表示“发送寄存器空了，可以放新数据”。
  *         死等这个标志，是为了保证上一个字节发完再发下一个，不会丢数据。
  */
void USART1_SendByte(uint16_t byte)
{
    while (USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET)
    {
        /* 等发送寄存器腾空 */
    }
    USART_SendData(USART1, byte);
}

/**
  * @brief  发送一整串文字
  * @param  str 以 '\0' 结尾的字符串
  * @note   一个字节一个字节地发，直到遇到字符串结尾 '\0' 为止。
  *         C 语言里字符串末尾自动有一个 '\0'，它不显示，只表示“到这结束”。
  */
void USART1_SendString(const char *str)
{
    while (*str != '\0')
    {
        USART1_SendByte((uint16_t)*str);   /* 发当前字符 */
        str++;                              /* 指针移到下一个字符 */
    }
}

/**
  * @brief  轮询收取一个字节：收到就放进 *pByte 并返回 1，没收到返回 0
  * @param  pByte: 指向“存放收到字节”的变量，由调用方提供
  * @retval 1 = 收到一个字节；0 = 当前没有数据
  * @note   放在 while(1) 里反复调用。查询 RXNE 标志，没数据立刻返回，不卡主循环。
  *
  *         为什么必须先用 USART_ReceiveData() 读走？
  *         读一次接收寄存器，硬件会自动清掉 RXNE 标志，
  *         表示“这个字节取走了，可以收下一个”。不读会一直重复同一个字节。
  *
  *         这里只负责“收”，不负责“回显和执行命令”——那些都在 app_control.c，
  *         这样串口驱动层和业务层分开，职责清楚。
  */
uint8_t USART1_ReceiveByte(uint8_t *pByte)
{
    if (USART_GetFlagStatus(USART1, USART_FLAG_RXNE) != RESET)
    {
        *pByte = (uint8_t)USART_ReceiveData(USART1);   /* 读走字节并清标志 */
        return 1U;
    }

    return 0U;
}
