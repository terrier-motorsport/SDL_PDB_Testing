/**
 * app_main.h - Glue between CubeMX main.c and the hardware test app.
 * main.c calls app_init() in USER CODE 2 and app_loop() in USER CODE 3.
 */
#ifndef APP_MAIN_H
#define APP_MAIN_H

void app_init(void);
void app_loop(void);

#endif
