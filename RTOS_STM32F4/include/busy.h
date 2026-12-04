#pragma once

#include <stdint.h>
#include "stm32f4xx.h"

static volatile uint32_t g_sink;
static uint32_t g_iters_per_ms;

static inline void dwt_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static inline void busy_calibrate(void)
{
    const uint32_t N = 200000U;
    dwt_init();

    for (int rep = 0; rep < 2; rep++) {
        uint32_t t0 = DWT->CYCCNT;
        for (uint32_t i = 0U; i < N; i++) {
            g_sink += i;
        }
        uint32_t dt = DWT->CYCCNT - t0;
        g_iters_per_ms = (uint32_t)(((uint64_t)N * (SystemCoreClock / 1000U)) / dt);
    }
}

static inline void busy_ms(uint32_t ms)
{
    uint32_t n = g_iters_per_ms * ms;
    for (uint32_t i = 0U; i < n; i++) {
        g_sink += i;
    }
}