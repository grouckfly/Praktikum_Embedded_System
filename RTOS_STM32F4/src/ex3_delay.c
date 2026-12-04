#include <stdio.h>
#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"
#include "busy.h"
#include "app.h"

#define USE_DELAY_UNTIL  1   
#define ENABLE_DISTURBER 0   
#define PERIOD_MS        10
#define WORK_MS          3
#define N_SAMPLES        200

static uint32_t ts[N_SAMPLES];

static void report(void)
{
    const uint32_t cyc_per_us = SystemCoreClock / 1000000U;
    uint32_t min = 0xFFFFFFFFU, max = 0U;
    uint64_t sum = 0ULL;

    for (int i = 1; i < N_SAMPLES; i++) {
        uint32_t d = ts[i] - ts[i - 1];
        if (d < min) { min = d; }
        if (d > max) { max = d; }
        sum += d;
    }

    uint32_t avg = (uint32_t)(sum / (N_SAMPLES - 1));
    printf("\r\n=== %s | disturber=%d ===\r\n",
           USE_DELAY_UNTIL ? "xTaskDelayUntil" : "vTaskDelay", ENABLE_DISTURBER);
    printf("Periode: min=%lu us, max=%lu us, rata-rata=%lu us, jitter (max-min)=%lu us\r\n",
           (unsigned long)(min / cyc_per_us),
           (unsigned long)(max / cyc_per_us),
           (unsigned long)(avg / cyc_per_us),
           (unsigned long)((max - min) / cyc_per_us));
}

static void periodic_task(void *pv)
{
    (void)pv;
    TickType_t xLast = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(PERIOD_MS);
    uint32_t misses = 0;

    for (int i = 0; i < N_SAMPLES; i++) {
        ts[i] = DWT->CYCCNT;
        HAL_GPIO_WritePin(GPIOD, GPIO_PIN_12, GPIO_PIN_SET);
        busy_ms(WORK_MS);
        HAL_GPIO_WritePin(GPIOD, GPIO_PIN_12, GPIO_PIN_RESET);
#if USE_DELAY_UNTIL
        if ((xTaskGetTickCount() - xLast) >= period) { misses++; }
        vTaskDelayUntil(&xLast, period);
#else
        vTaskDelay(period);
#endif
    }

    report();
    printf("Deadline terlewat (hanya relevan untuk DelayUntil): %lu\r\n", (unsigned long)misses);
    vTaskDelete(NULL);
}

#if ENABLE_DISTURBER
static void disturber_task(void *pv)
{
    (void)pv;
    TickType_t xLast = xTaskGetTickCount();
    for (;;) {
        HAL_GPIO_WritePin(GPIOD, GPIO_PIN_13, GPIO_PIN_SET);
        busy_ms(2);
        HAL_GPIO_WritePin(GPIOD, GPIO_PIN_13, GPIO_PIN_RESET);
        vTaskDelayUntil(&xLast, pdMS_TO_TICKS(7));
    }
}
#endif

void ex3_start(void)
{
    log_init();
    busy_calibrate();
    xTaskCreate(periodic_task, "periodic", 512, NULL, 3, NULL);
#if ENABLE_DISTURBER
    xTaskCreate(disturber_task, "disturber", 128, NULL, 5, NULL);
#endif
}