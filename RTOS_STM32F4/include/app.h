#pragma once

#include "stm32f4xx_hal.h"

#define ACTIVE_EXERCISE 1

extern UART_HandleTypeDef huart1;

void log_init(void);
void ex1_start(void);
void ex2_start(void);
void ex3_start(void);
void ex4_start(void);