/* touch.h — XPT2046 resistive touch for the CYD. */
#pragma once

#include <stdbool.h>

#include "esp_err.h"

esp_err_t cyd_touch_init(void);

/* Returns true and the screen coordinates (0..LCD_W-1, 0..LCD_H-1) while the panel is pressed. */
bool cyd_touch_read(int *x, int *y);
