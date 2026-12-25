#include "debug.h"

#define LED_NUM 6

/* LED 引脚表：PA0~PA5 对应 6 个 LED */
const uint16_t LED_PIN[LED_NUM] = {
    GPIO_Pin_0, GPIO_Pin_1, GPIO_Pin_2,
    GPIO_Pin_3, GPIO_Pin_4, GPIO_Pin_5
};

volatile u8 ledIndex = 0;   /* 当前点亮的 LED 序号 */
volatile u8 runFlag  = 1;   /* 1 运行，0 暂停 */
volatile u8 workMode = 1;   /* 1 单向，2 双向往返 */
volatile u8 rxData   = 0;   /* 串口收到的字节 */
volatile u8 dir      = 1;   /* 双向模式下的方向 */

/* ---------- GPIO 初始化 ---------- */
void LED_GPIO_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);

    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_2 |
                                    GPIO_Pin_3 | GPIO_Pin_4 | GPIO_Pin_5;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_Out_PP;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    /* 上电全部熄灭（低电平点亮） */
    GPIO_SetBits(GPIOA, GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_2 |
                        GPIO_Pin_3 | GPIO_Pin_4 | GPIO_Pin_5);
}

/* ---------- 点亮指定序号 LED ---------- */
void LED_Show(u8 index)
{
    u8 i;
    for (i = 0; i < LED_NUM; i++)
    {
        if (i == index)
            GPIO_ResetBits(GPIOA, LED_PIN[i]);  /* 点亮的那个拉低 */
        else
            GPIO_SetBits(GPIOA, LED_PIN[i]);
    }
}

/* ---------- TIM6 初始化，period_ms 为切换周期 ---------- */
void TIM6_Init(u16 period_ms)
{
    TIM_TimeBaseInitTypeDef TIM_TimeBaseStructure = {0};
    NVIC_InitTypeDef NVIC_InitStructure = {0};

    /* TIM6 挂载在 APB1 */
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_TIM6, ENABLE);

    /* 144MHz / 14400 = 10kHz，计数 1 次 = 0.1ms */
    TIM_TimeBaseStructure.TIM_Prescaler     = 14400 - 1;
    TIM_TimeBaseStructure.TIM_Period        = period_ms * 10 - 1;
    TIM_TimeBaseStructure.TIM_ClockDivision = TIM_CKD_DIV1;
    TIM_TimeBaseStructure.TIM_CounterMode   = TIM_CounterMode_Up;
    TIM_TimeBaseInit(TIM6, &TIM_TimeBaseStructure);

    /* 只开更新中断，其余中断保持关闭 */
    TIM_ITConfig(TIM6, TIM_IT_Update, ENABLE);
    TIM_ITConfig(TIM6, TIM_IT_CC1, DISABLE);
    TIM_ITConfig(TIM6, TIM_IT_CC2, DISABLE);
    TIM_ITConfig(TIM6, TIM_IT_CC3, DISABLE);
    TIM_ITConfig(TIM6, TIM_IT_CC4, DISABLE);

    NVIC_InitStructure.NVIC_IRQChannel                   = TIM6_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 1;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 1;
    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

    TIM_ClearITPendingBit(TIM6, TIM_IT_Update);
    TIM_Cmd(TIM6, ENABLE);
}

/* ---------- 动态修改切换速度 ---------- */
void TIM6_SetPeriod(u16 period_ms)
{
    TIM_SetAutoreload(TIM6, period_ms * 10 - 1);
    TIM_SetCounter(TIM6, 0);
}

/* ---------- UART1 初始化：115200 8N1 ---------- */
void UART1_Init(u32 baudrate)
{
    GPIO_InitTypeDef GPIO_InitStructure = {0};
    USART_InitTypeDef USART_InitStructure = {0};
    NVIC_InitTypeDef NVIC_InitStructure = {0};

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_USART1, ENABLE);

    /* PA9 发送 */
    GPIO_InitStructure.GPIO_Pin   = GPIO_Pin_9;
    GPIO_InitStructure.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_InitStructure.GPIO_Mode  = GPIO_Mode_AF_PP;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    /* PA10 接收 */
    GPIO_InitStructure.GPIO_Pin  = GPIO_Pin_10;
    GPIO_InitStructure.GPIO_Mode = GPIO_Mode_IN_FLOATING;
    GPIO_Init(GPIOA, &GPIO_InitStructure);

    USART_InitStructure.USART_BaudRate            = baudrate;
    USART_InitStructure.USART_WordLength          = USART_WordLength_8b;
    USART_InitStructure.USART_StopBits            = USART_StopBits_1;
    USART_InitStructure.USART_Parity              = USART_Parity_No;
    USART_InitStructure.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    USART_InitStructure.USART_Mode                = USART_Mode_Tx | USART_Mode_Rx;
    USART_Init(USART1, &USART_InitStructure);

    USART_ITConfig(USART1, USART_IT_RXNE, ENABLE);

    NVIC_InitStructure.NVIC_IRQChannel                   = USART1_IRQn;
    NVIC_InitStructure.NVIC_IRQChannelPreemptionPriority = 2;
    NVIC_InitStructure.NVIC_IRQChannelSubPriority        = 2;
    NVIC_InitStructure.NVIC_IRQChannelCmd                = ENABLE;
    NVIC_Init(&NVIC_InitStructure);

    USART_Cmd(USART1, ENABLE);
}

/* ---------- TIM6 中断：流水灯切换 ---------- */
void TIM6_IRQHandler(void) __attribute__((interrupt("WCH-Interrupt-fast")));
void TIM6_IRQHandler(void)
{
    if (TIM_GetITStatus(TIM6, TIM_IT_Update) != RESET)
    {
        TIM_ClearITPendingBit(TIM6, TIM_IT_Update);

        if (runFlag)
        {
            if (workMode == 1)          /* 单向流动 */
            {
                ledIndex++;
                if (ledIndex >= LED_NUM) ledIndex = 0;
            }
            else                        /* 双向往返 */
            {
                if (dir)
                {
                    ledIndex++;
                    if (ledIndex >= LED_NUM - 1) dir = 0;
                }
                else
                {
                    if (ledIndex == 0) dir = 1;
                    else ledIndex--;
                }
            }
            LED_Show(ledIndex);
        }
    }
}

/* ---------- UART1 中断：接收单字节指令 ---------- */
void USART1_IRQHandler(void) __attribute__((interrupt("WCH-Interrupt-fast")));
void USART1_IRQHandler(void)
{
    if (USART_GetITStatus(USART1, USART_IT_RXNE) != RESET)
    {
        USART_ClearITPendingBit(USART1, USART_IT_RXNE);
        rxData = USART_ReceiveData(USART1);
    }
}

/* ---------- 指令解析 ---------- */
void Command_Handle(u8 cmd)
{
    /* 1~9：切换周期 100ms ~ 900ms */
    if (cmd >= '1' && cmd <= '9')
    {
        TIM6_SetPeriod((u16)(cmd - '0') * 100);
    }
    else if (cmd == 'p' || cmd == 'P')  /* 暂停 / 继续 */
    {
        runFlag = !runFlag;
    }
    else if (cmd == 'a' || cmd == 'A')  /* 单向模式 */
    {
        workMode = 1;
        ledIndex = 0;
    }
    else if (cmd == 'b' || cmd == 'B')  /* 双向模式 */
    {
        workMode = 2;
        ledIndex = 0;
        dir = 1;
    }
}

int main(void)
{
    NVIC_PriorityGroupConfig(NVIC_PriorityGroup_2);
    SystemCoreClockUpdate();

    LED_GPIO_Init();
    TIM6_Init(500);         /* 默认 500ms 切换一次 */
    UART1_Init(115200);

    LED_Show(0);

    while (1)
    {
        if (rxData != 0)
        {
            Command_Handle(rxData);
            rxData = 0;
        }
    }
}
