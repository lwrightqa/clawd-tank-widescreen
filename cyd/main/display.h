/* display.h — ILI9341 bring-up and strip-based drawing for the CYD. */
#pragma once

#include <stdint.h>

#include "esp_err.h"
#include "esp_lcd_types.h"

/* Fills `buf` with the rows [y0, y0 + rows) of the frame, row-major RGB565. */
typedef void (*display_render_fn)(uint16_t *buf, int y0, int rows, void *ctx);

esp_err_t display_init(void);

/* Renders the whole screen strip by strip and pushes each strip to the panel. */
void display_draw_frame(display_render_fn render, void *ctx);

/* Convert 8-bit RGB to RGB565. */
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | (((b) & 0xF8) >> 3)))
