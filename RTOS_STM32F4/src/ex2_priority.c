#include <stdio.h>
#include "FreeRTOS.h"
#include "task.h"
#include "busy.h"
#include "app.h"

#define SCENARIO 1  

#if SCENARIO == 1
  #define PRIO_A 1
  #define PRIO_B 3
#elif SCENARIO == 2
  #define PRIO_A 2
  #define PRIO_B 2
#else
  #define PRIO_A 4
  #define PRIO_B 2
#endif
#define PRIO_MON 5

static volatile uint32_t g_count_a = 0;
static volatile uint32_t g_count_b = 0;

static void task_a(void *pv)
{
    (void)pv;
    for (;;) {
        g_count_a++;
    }
}

static void task_b(void *pv)
{
    (void)pv;
    for (;;) {
        HAL_GPIO_WritePin(GPIOD, GPIO_PIN_12, GPIO_PIN_SET);
        busy_ms(5);
        HAL_GPIO_WritePin(GPIOD, GPIO_PIN_12, GPIO_PIN_RESET);
        g_count_b++;
        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

static void monitor_task(void *pv)
{
    (void)pv;
    uint32_t last_a = 0, last_b = 0;
    TickType_t xLast = xTaskGetTickCount();

    for (;;) {
        vTaskDelayUntil(&xLast, pdMS_TO_TICKS(1000));
        uint32_t a = g_count_a, b = g_count_b;
        printf("SCENARIO %d | A: %lu iter/s | B: %lu job/s\r\n",
               SCENARIO, (unsigned long)(a - last_a), (unsigned long)(b - last_b));
        last_a = a;
        last_b = b;
    }
}

void ex2_start(void)
{
    log_init();
    busy_calibrate();
    xTaskCreate(task_a,       "task_A",  128, NULL, PRIO_A,   NULL);
    xTaskCreate(task_b,       "task_B",  128, NULL, PRIO_B,   NULL);
    xTaskCreate(monitor_task, "monitor", 512, NULL, PRIO_MON, NULL);
}