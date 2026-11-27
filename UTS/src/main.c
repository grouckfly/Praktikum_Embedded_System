#include "stm32f4xx_hal.h"
#include <stdint.h>

// Protokol paket 7 byte (6 byte payload + 1 byte checksum mod-256)
#define PACKET_SIZE     7U
#define HDR_CMD         0x55U
#define HDR_BTN         0xAAU
#define DEBOUNCE_MS     50U

ADC_HandleTypeDef  hadc1;
DMA_HandleTypeDef  hdma_adc1;
TIM_HandleTypeDef  htim2;
UART_HandleTypeDef huart1;
DMA_HandleTypeDef  hdma_usart1_tx;

volatile uint16_t adc_dma_buf[3];
volatile uint16_t adc_snap[3];
uint8_t           tx_pkt[PACKET_SIZE];
uint8_t           rx_pkt[PACKET_SIZE];
uint8_t           rx_byte = 0;
uint8_t           rx_idx = 0;

// Flag independen per sumber agar ADC, Button, dan UART RX berjalan bersamaan tanpa saling blokir
volatile uint8_t  adc_ready = 0;
volatile uint8_t  btn_ready = 0;
volatile uint8_t  rx_ack[4] = {0};
volatile uint32_t last_btn_tick = 0;
volatile uint32_t btn_count = 0;

static const uint8_t  led_cmds[4] = {'U', 'I', 'O', 'P'};
static const uint16_t led_pins[4] = {GPIO_PIN_12, GPIO_PIN_13, GPIO_PIN_14, GPIO_PIN_15};

void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_ADC1_Init(void);
static void MX_TIM2_Init(void);
static void MX_USART1_UART_Init(void);

// Hitung checksum penjumlahan 6 byte pertama modulo 256
static uint8_t Calc_Checksum(const uint8_t *buf)
{
    uint16_t sum = 0;
    for (uint8_t i = 0; i < 6U; i++) {
        sum += buf[i];
    }
    return (uint8_t)(sum & 0xFFU);
}

int main(void)
{
    HAL_Init();
    SystemClock_Config();

    MX_GPIO_Init();
    MX_DMA_Init();
    MX_ADC1_Init();
    MX_TIM2_Init();
    MX_USART1_UART_Init();

    HAL_UART_Receive_IT(&huart1, &rx_byte, 1U);
    HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_dma_buf, 3U);
    HAL_TIM_Base_Start(&htim2);

    while (1)
    {
        // Arbiter non-blocking memakai state TX bawaan HAL (7 byte @ 115200 bps = ~0.61 ms)
        if (huart1.gState == HAL_UART_STATE_READY)
        {
            if (btn_ready)
            {
                btn_ready = 0U;
                uint32_t cnt = btn_count;
                tx_pkt[0] = HDR_BTN;
                tx_pkt[1] = 0x01U;
                tx_pkt[2] = (uint8_t)((cnt >> 24) & 0xFFU);
                tx_pkt[3] = (uint8_t)((cnt >> 16) & 0xFFU);
                tx_pkt[4] = (uint8_t)((cnt >> 8)  & 0xFFU);
                tx_pkt[5] = (uint8_t)(cnt & 0xFFU);
                tx_pkt[6] = Calc_Checksum(tx_pkt);
                HAL_UART_Transmit_DMA(&huart1, tx_pkt, PACKET_SIZE);
                continue;
            }

            uint8_t sent_ack = 0U;
            for (uint8_t i = 0; i < 4U; i++)
            {
                if (rx_ack[i])
                {
                    rx_ack[i] = 0U;
                    tx_pkt[0] = HDR_CMD;
                    tx_pkt[1] = led_cmds[i];
                    tx_pkt[2] = (uint8_t)HAL_GPIO_ReadPin(GPIOD, led_pins[i]);
                    tx_pkt[3] = 0U;
                    tx_pkt[4] = 0U;
                    tx_pkt[5] = 0U;
                    tx_pkt[6] = Calc_Checksum(tx_pkt);
                    HAL_UART_Transmit_DMA(&huart1, tx_pkt, PACKET_SIZE);
                    sent_ack = 1U;
                    break;
                }
            }
            if (sent_ack) {
                continue;
            }

            if (adc_ready)
            {
                adc_ready = 0U;
                for (uint8_t i = 0; i < 3U; i++)
                {
                    uint16_t val = adc_snap[i];
                    tx_pkt[i * 2U]      = (uint8_t)((val >> 8) & 0xFFU);
                    tx_pkt[i * 2U + 1U] = (uint8_t)(val & 0xFFU);
                }
                tx_pkt[6] = Calc_Checksum(tx_pkt);
                HAL_UART_Transmit_DMA(&huart1, tx_pkt, PACKET_SIZE);
            }
        }
    }
}

// Terima paket 7 byte dari PC dengan sinkronisasi header 0x55 dan validasi checksum
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        if (rx_idx != 0U || rx_byte == HDR_CMD)
        {
            rx_pkt[rx_idx++] = rx_byte;
            if (rx_idx >= PACKET_SIZE)
            {
                rx_idx = 0U;
                if (Calc_Checksum(rx_pkt) == rx_pkt[6])
                {
                    uint8_t cmd = (rx_pkt[1] >= 'a' && rx_pkt[1] <= 'z')
                                  ? (uint8_t)(rx_pkt[1] - 32U)
                                  : rx_pkt[1];
                    for (uint8_t i = 0; i < 4U; i++)
                    {
                        if (cmd == led_cmds[i])
                        {
                            HAL_GPIO_TogglePin(GPIOD, led_pins[i]);
                            rx_ack[i] = 1U;
                            break;
                        }
                    }
                }
            }
        }
        HAL_UART_Receive_IT(&huart1, &rx_byte, 1U);
    }
}

// Interrupt tombol eksternal PB0 (Active-Low) dengan non-blocking debounce 50 ms
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_0)
    {
        uint32_t now = HAL_GetTick();
        if ((now - last_btn_tick) >= DEBOUNCE_MS)
        {
            if (HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_0) == GPIO_PIN_RESET)
            {
                last_btn_tick = now;
                btn_count++;
                HAL_GPIO_TogglePin(GPIOD, GPIO_PIN_13);
                btn_ready = 1U;
            }
        }
    }
}

// Callback DMA setelah 3 channel ADC1 (PA1, PA2, PA3) selesai disampling serentak
void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    if (hadc->Instance == ADC1)
    {
        adc_snap[0] = adc_dma_buf[0] & 0x0FFFU;
        adc_snap[1] = adc_dma_buf[1] & 0x0FFFU;
        adc_snap[2] = adc_dma_buf[2] & 0x0FFFU;
        adc_ready = 1U;
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1)
    {
        rx_idx = 0U;
        HAL_UART_Receive_IT(&huart1, &rx_byte, 1U);
    }
}

void SysTick_Handler(void)          { HAL_IncTick(); }
void EXTI0_IRQHandler(void)         { HAL_GPIO_EXTI_IRQHandler(GPIO_PIN_0); }
void DMA2_Stream0_IRQHandler(void)  { HAL_DMA_IRQHandler(&hdma_adc1); }
void DMA2_Stream7_IRQHandler(void)  { HAL_DMA_IRQHandler(&hdma_usart1_tx); }
void USART1_IRQHandler(void)        { HAL_UART_IRQHandler(&huart1); }

// Clock sistem: HSE 8 MHz -> PLL 168 MHz (AHB 168 MHz, APB1 42 MHz, APB2 84 MHz)
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    RCC_OscInitStruct.HSEState = RCC_HSE_ON;
    RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    RCC_OscInitStruct.PLL.PLLM = 8;
    RCC_OscInitStruct.PLL.PLLN = 336;
    RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
    RCC_OscInitStruct.PLL.PLLQ = 7;
    HAL_RCC_OscConfig(&RCC_OscInitStruct);

    RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                  RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;
    HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5);
}

static void MX_GPIO_Init(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_SYSCFG_CLK_ENABLE();

    HAL_GPIO_WritePin(GPIOD, GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15, GPIO_PIN_RESET);

    GPIO_InitStruct.Pin = GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = GPIO_PIN_0;
    GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_3;
    GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

    GPIO_InitStruct.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
    GPIO_InitStruct.Alternate = GPIO_AF7_USART1;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    HAL_NVIC_SetPriority(EXTI0_IRQn, 2, 0);
    HAL_NVIC_EnableIRQ(EXTI0_IRQn);
}

static void MX_DMA_Init(void)
{
    __HAL_RCC_DMA2_CLK_ENABLE();

    HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 1, 0);
    HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);

    HAL_NVIC_SetPriority(DMA2_Stream7_IRQn, 1, 1);
    HAL_NVIC_EnableIRQ(DMA2_Stream7_IRQn);
}

// ADC1 Scan 3 channel (PA1-PA3) 12-bit dipicu TIM2 TRGO, transfer via DMA2 Circular
static void MX_ADC1_Init(void)
{
    ADC_ChannelConfTypeDef sConfig = {0};

    __HAL_RCC_ADC1_CLK_ENABLE();

    hdma_adc1.Instance = DMA2_Stream0;
    hdma_adc1.Init.Channel = DMA_CHANNEL_0;
    hdma_adc1.Init.Direction = DMA_PERIPH_TO_MEMORY;
    hdma_adc1.Init.PeriphInc = DMA_PINC_DISABLE;
    hdma_adc1.Init.MemInc = DMA_MINC_ENABLE;
    hdma_adc1.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    hdma_adc1.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
    hdma_adc1.Init.Mode = DMA_CIRCULAR;
    hdma_adc1.Init.Priority = DMA_PRIORITY_HIGH;
    hdma_adc1.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    HAL_DMA_Init(&hdma_adc1);

    __HAL_LINKDMA(&hadc1, DMA_Handle, hdma_adc1);

    hadc1.Instance = ADC1;
    hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
    hadc1.Init.Resolution = ADC_RESOLUTION_12B;
    hadc1.Init.ScanConvMode = ENABLE;
    hadc1.Init.ContinuousConvMode = DISABLE;
    hadc1.Init.DiscontinuousConvMode = DISABLE;
    hadc1.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_RISING;
    hadc1.Init.ExternalTrigConv = ADC_EXTERNALTRIGCONV_T2_TRGO;
    hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    hadc1.Init.NbrOfConversion = 3;
    hadc1.Init.DMAContinuousRequests = ENABLE;
    hadc1.Init.EOCSelection = ADC_EOC_SEQ_CONV;
    HAL_ADC_Init(&hadc1);

    sConfig.SamplingTime = ADC_SAMPLETIME_84CYCLES;

    sConfig.Channel = ADC_CHANNEL_1;
    sConfig.Rank = 1;
    HAL_ADC_ConfigChannel(&hadc1, &sConfig);

    sConfig.Channel = ADC_CHANNEL_2;
    sConfig.Rank = 2;
    HAL_ADC_ConfigChannel(&hadc1, &sConfig);

    sConfig.Channel = ADC_CHANNEL_3;
    sConfig.Rank = 3;
    HAL_ADC_ConfigChannel(&hadc1, &sConfig);
}

// Timer 2: TIM2CLK (84 MHz) / (8400 * 200) = 50 Hz (interval 20 ms) sebagai TRGO ADC
static void MX_TIM2_Init(void)
{
    TIM_ClockConfigTypeDef sClockSourceConfig = {0};
    TIM_MasterConfigTypeDef sMasterConfig = {0};

    __HAL_RCC_TIM2_CLK_ENABLE();

    htim2.Instance = TIM2;
    htim2.Init.Prescaler = 8400 - 1;
    htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim2.Init.Period = 200 - 1;
    htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    HAL_TIM_Base_Init(&htim2);

    sClockSourceConfig.ClockSource = TIM_CLOCKSOURCE_INTERNAL;
    HAL_TIM_ConfigClockSource(&htim2, &sClockSourceConfig);

    sMasterConfig.MasterOutputTrigger = TIM_TRGO_UPDATE;
    sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
    HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig);
}

// USART1 (PB6=TX, PB7=RX) 115200 8N1: TX via DMA2 Stream7 Normal, RX via Interrupt
static void MX_USART1_UART_Init(void)
{
    __HAL_RCC_USART1_CLK_ENABLE();

    hdma_usart1_tx.Instance = DMA2_Stream7;
    hdma_usart1_tx.Init.Channel = DMA_CHANNEL_4;
    hdma_usart1_tx.Init.Direction = DMA_MEMORY_TO_PERIPH;
    hdma_usart1_tx.Init.PeriphInc = DMA_PINC_DISABLE;
    hdma_usart1_tx.Init.MemInc = DMA_MINC_ENABLE;
    hdma_usart1_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    hdma_usart1_tx.Init.MemDataAlignment = DMA_MDATAALIGN_BYTE;
    hdma_usart1_tx.Init.Mode = DMA_NORMAL;
    hdma_usart1_tx.Init.Priority = DMA_PRIORITY_MEDIUM;
    hdma_usart1_tx.Init.FIFOMode = DMA_FIFOMODE_DISABLE;
    HAL_DMA_Init(&hdma_usart1_tx);

    __HAL_LINKDMA(&huart1, hdmatx, hdma_usart1_tx);

    huart1.Instance = USART1;
    huart1.Init.BaudRate = 115200;
    huart1.Init.WordLength = UART_WORDLENGTH_8B;
    huart1.Init.StopBits = UART_STOPBITS_1;
    huart1.Init.Parity = UART_PARITY_NONE;
    huart1.Init.Mode = UART_MODE_TX_RX;
    huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
    huart1.Init.OverSampling = UART_OVERSAMPLING_16;
    HAL_UART_Init(&huart1);

    HAL_NVIC_SetPriority(USART1_IRQn, 1, 2);
    HAL_NVIC_EnableIRQ(USART1_IRQn);
}
