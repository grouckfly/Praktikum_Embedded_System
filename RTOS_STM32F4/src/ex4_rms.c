#include <stdio.h>
#include <stdint.h>
#include "FreeRTOS.h"
#include "task.h"
#include "busy.h"
#include "app.h"

#define SCALE       10  
#define CONFIG_SET  0   
#define RUN_SECONDS 30

static const uint32_t    C_TABLE[3][3] = { {1, 2, 1}, {1, 2, 3}, {2, 3, 1} };
static const uint32_t    T_UNITS[3]    = { 4, 6, 12 };
static const UBaseType_t PRIO[3]       = { 4, 3, 2 };
static const uint16_t    PINS[3]       = { GPIO_PIN_12, GPIO_PIN_13, GPIO_PIN_14 };

typedef struct {
    int idx;
    const char *name;
    uint32_t C_ms, T_ms;
    volatile uint32_t jobs, misses, max_resp_ms;
} rt_task_t;

static rt_task_t  g_tasks[3];
static TickType_t g_start;

static void rt_task(void *pv)
{
    rt_task_t *t = (rt_task_t *)pv;
    const TickType_t period = pdMS_TO_TICKS(t->T_ms);
    TickType_t now = xTaskGetTickCount();

    if (g_start > now) {
        vTaskDelay(g_start - now);
    }
    TickType_t xLast = g_start;

    for (;;) {
        GPIOD->BSRR = PINS[t->idx];
        busy_ms(t->C_ms);
        GPIOD->BSRR = (uint32_t)PINS[t->idx] << 16U;

        uint32_t resp = (xTaskGetTickCount() - xLast) * portTICK_PERIOD_MS;
        t->jobs++;
        if (resp > t->max_resp_ms) { t->max_resp_ms = resp; }
        if (resp > t->T_ms)        { t->misses++; }

        vTaskDelayUntil(&xLast, period);
    }
}

static void reporter_task(void *pv)
{
    (void)pv;
    vTaskDelay(pdMS_TO_TICKS(RUN_SECONDS * 1000UL));
    printf("\r\n=== HASIL (CONFIG_SET=%d, SCALE=%d, %d detik) ===\r\n",
           CONFIG_SET, SCALE, RUN_SECONDS);
    for (int i = 0; i < 3; i++) {
        const rt_task_t *t = &g_tasks[i];
        printf("%s: C=%3lu ms T=%3lu ms prio=%u | jobs=%lu max_resp=%lu ms deadline_miss=%lu\r\n",
               t->name, (unsigned long)t->C_ms, (unsigned long)t->T_ms,
               (unsigned)PRIO[i], (unsigned long)t->jobs,
               (unsigned long)t->max_resp_ms, (unsigned long)t->misses);
    }
    vTaskDelete(NULL);
}

void ex4_start(void)
{
    static const char *names[3] = { "tau1", "tau2", "tau3" };
    uint32_t num = 0;

    log_init();
    busy_calibrate();

    for (int i = 0; i < 3; i++) {
        g_tasks[i].idx  = i;
        g_tasks[i].name = names[i];
        g_tasks[i].C_ms = C_TABLE[CONFIG_SET][i] * SCALE;
        g_tasks[i].T_ms = T_UNITS[i] * SCALE;
        num += C_TABLE[CONFIG_SET][i] * (12U / T_UNITS[i]);
    }

    uint32_t u_x1000 = (num * 1000U + 6U) / 12U;
    printf("U = %lu.%03lu | batas Liu-Layland (n=3) = 0.780\r\n",
           (unsigned long)(u_x1000 / 1000U), (unsigned long)(u_x1000 % 1000U));

    g_start = xTaskGetTickCount() + pdMS_TO_TICKS(200);
    for (int i = 0; i < 3; i++) {
        xTaskCreate(rt_task, names[i], 256, &g_tasks[i], PRIO[i], NULL);
    }
    xTaskCreate(reporter_task, "reporter", 512, NULL, 5, NULL);
}