#include <stdio.h>
#include "app.h"

#define USE_ITM 0

int _write(int file, char *ptr, int len)
{
    (void)file;
#if USE_ITM
    for (int i = 0; i < len; i++) {
        ITM_SendChar((uint32_t)ptr[i]);
    }
#else
    HAL_UART_Transmit(&huart1, (uint8_t *)ptr, (uint16_t)len, HAL_MAX_DELAY);
#endif
    return len;
}

void log_init(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
}