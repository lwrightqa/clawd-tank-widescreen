/* board_cyd.h — pin map and geometry for the ESP32-2432S028R ("CYD", 2.8", ILI9341, resistive touch).
 *
 * Pins are the commonly documented CYD values. Check them against your board before flashing.
 * The touch calibration numbers are typical starting values; calibrate them on your unit.
 */
#pragma once

#include "driver/spi_common.h"

#define LCD_W           320
#define LCD_H           240
#define LCD_STRIP_ROWS  32      /* rows rendered and pushed per strip (32 * 320 * 2 bytes = 20 KB) */

/* Display: ILI9341 on the HSPI bus. */
#define LCD_SPI_HOST    SPI2_HOST
#define LCD_PIN_MOSI    13
#define LCD_PIN_MISO    12
#define LCD_PIN_SCLK    14
#define LCD_PIN_CS      15
#define LCD_PIN_DC      2
#define LCD_PIN_BL      21      /* backlight, high = on */
#define LCD_PIXEL_CLOCK_HZ  (40 * 1000 * 1000)

/* Landscape orientation. Flip these if the picture is rotated or mirrored. */
#define LCD_SWAP_XY     1
#define LCD_MIRROR_X    1
#define LCD_MIRROR_Y    0

/* Touch: XPT2046 on the VSPI bus, separate from the display. */
#define TOUCH_SPI_HOST  SPI3_HOST
#define TOUCH_PIN_CLK   25
#define TOUCH_PIN_MOSI  32
#define TOUCH_PIN_MISO  39
#define TOUCH_PIN_CS    33
#define TOUCH_PIN_IRQ   36      /* active low while pressed */
#define TOUCH_CLOCK_HZ  (2 * 1000 * 1000)

/* Raw XPT2046 values at the edges of the screen (12-bit, 0..4095). Calibrate per unit. */
#define TOUCH_RAW_X_MIN 200
#define TOUCH_RAW_X_MAX 3800
#define TOUCH_RAW_Y_MIN 200
#define TOUCH_RAW_Y_MAX 3800
