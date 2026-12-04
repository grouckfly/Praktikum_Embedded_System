#include "stm32f4xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"

typedef struct {
    uint16_t    pin;
    uint32_t    period_ms;
    const char *name;
} LedCfg_t;

static const LedCfg_t led_cfg[4] = {
    { GPIO_PIN_12,  250U, "LED_Green"  },
    { GPIO_PIN_13,  500U, "LED_Orange" },
    { GPIO_PIN_14, 1000U, "LED_Red"    },
    { GPIO_PIN_15, 2000U, "LED_Blue"   }
};

extern void xPortSysTickHandler(void);

void SysTick_Handler(void)
{
    HAL_IncTick();
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        xPortSysTickHandler();
    }
}

static void Task_LED(void *pvParameters)
{
    const LedCfg_t *cfg = (const LedCfg_t *)pvParameters;
    TickType_t last_wake = xTaskGetTickCount();
    const TickType_t freq = pdMS_TO_TICKS(cfg->period_ms);

    for (;;) {
        HAL_GPIO_TogglePin(GPIOD, cfg->pin);
        vTaskDelayUntil(&last_wake, freq);
    }
}

static void SystemClock_Config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState       = RCC_HSE_ON;
    osc.PLL.PLLState   = RCC_PLL_ON;
    osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM       = 8;
    osc.PLL.PLLN       = 336;
    osc.PLL.PLLP       = RCC_PLLP_DIV2;
    osc.PLL.PLLQ       = 7;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) { while (1); }

    clk.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV4;
    clk.APB2CLKDivider = RCC_HCLK_DIV2;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_5) != HAL_OK) { while (1); }
}

static void GPIO_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    const uint16_t pins = GPIO_PIN_12 | GPIO_PIN_13 | GPIO_PIN_14 | GPIO_PIN_15;

    __HAL_RCC_GPIOD_CLK_ENABLE();
    HAL_GPIO_WritePin(GPIOD, pins, GPIO_PIN_RESET);

    gpio.Pin   = pins;
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOD, &gpio);
}

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    GPIO_Init();

    for (uint8_t i = 0U; i < 4U; i++) {
        BaseType_t ok = xTaskCreate(Task_LED, led_cfg[i].name, configMINIMAL_STACK_SIZE,
                                    (void *)&led_cfg[i], tskIDLE_PRIORITY + 1, NULL);
        configASSERT(ok == pdPASS);
    }

    vTaskStartScheduler();
    while (1);
}

void vApplicationStackOverflowHook(TaskHandle_t xTask, char *pcTaskName)
{
    (void)xTask; (void)pcTaskName;
    taskDISABLE_INTERRUPTS();
    for (;;);
}

void vApplicationMallocFailedHook(void)
{
    taskDISABLE_INTERRUPTS();
    for (;;);
}