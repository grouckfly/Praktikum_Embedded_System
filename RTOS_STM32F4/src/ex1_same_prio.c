#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "busy.h"
#include "app.h"

typedef struct {
    const char   *label;
    GPIO_TypeDef *port;
    uint16_t      pin;
    uint32_t      delay_ms;
} blink_cfg_t;

static const blink_cfg_t cfg_a = { "A", GPIOD, GPIO_PIN_12, 500 };
static const blink_cfg_t cfg_b = { "B", GPIOD, GPIO_PIN_13, 800 };

static void blink_task(void *pv)
{
    const blink_cfg_t *cfg = (const blink_cfg_t *)pv;
    for (;;) {
        HAL_GPIO_TogglePin(cfg->port, cfg->pin);
        printf("[%6lu ms] task %s\r\n",
               (unsigned long)(xTaskGetTickCount() * portTICK_PERIOD_MS),
               cfg->label);
        vTaskDelay(pdMS_TO_TICKS(cfg->delay_ms));
    }
}

void ex1_start(void)
{
    log_init();
    BaseType_t ok_a = xTaskCreate(blink_task, "blink_A", 512, (void *)&cfg_a, 2, NULL);
    BaseType_t ok_b = xTaskCreate(blink_task, "blink_B", 512, (void *)&cfg_b, 2, NULL);
    configASSERT(ok_a == pdPASS && ok_b == pdPASS);
}