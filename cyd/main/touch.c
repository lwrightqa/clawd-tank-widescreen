/* touch.c — see touch.h */
#include "touch.h"

#include "board_cyd.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"

static spi_device_handle_t touch_dev;

#define XPT_CMD_X  0xD0 /* 12-bit, differential, X position */
#define XPT_CMD_Y  0x90 /* 12-bit, differential, Y position */

static int read_channel(uint8_t cmd)
{
    uint8_t tx[3] = { cmd, 0, 0 };
    uint8_t rx[3] = { 0, 0, 0 };
    spi_transaction_t t = {
        .length = 24,
        .tx_buffer = tx,
        .rx_buffer = rx,
    };
    if (spi_device_polling_transmit(touch_dev, &t) != ESP_OK) {
        return -1;
    }
    return ((rx[1] << 8) | rx[2]) >> 3;
}

static int map_range(int raw, int raw_min, int raw_max, int out_max)
{
    int v = (raw - raw_min) * out_max / (raw_max - raw_min);
    if (v < 0) v = 0;
    if (v >= out_max) v = out_max - 1;
    return v;
}

esp_err_t cyd_touch_init(void)
{
    spi_bus_config_t bus = {
        .mosi_io_num = TOUCH_PIN_MOSI,
        .miso_io_num = TOUCH_PIN_MISO,
        .sclk_io_num = TOUCH_PIN_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4,
    };
    esp_err_t err = spi_bus_initialize(TOUCH_SPI_HOST, &bus, SPI_DMA_DISABLED);
    if (err != ESP_OK) {
        return err;
    }
    spi_device_interface_config_t dev = {
        .clock_speed_hz = TOUCH_CLOCK_HZ,
        .mode = 0,
        .spics_io_num = TOUCH_PIN_CS,
        .queue_size = 1,
    };
    err = spi_bus_add_device(TOUCH_SPI_HOST, &dev, &touch_dev);
    if (err != ESP_OK) {
        return err;
    }

    gpio_reset_pin(TOUCH_PIN_IRQ);
    gpio_set_direction(TOUCH_PIN_IRQ, GPIO_MODE_INPUT);
    return ESP_OK;
}

bool cyd_touch_read(int *x, int *y)
{
    if (gpio_get_level(TOUCH_PIN_IRQ) != 0) {
        return false;
    }

    /* Average a few samples to steady the reading. */
    long sx = 0, sy = 0;
    int n = 0;
    for (int i = 0; i < 4; i++) {
        int rx = read_channel(XPT_CMD_X);
        int ry = read_channel(XPT_CMD_Y);
        if (rx < 0 || ry < 0) {
            return false;
        }
        sx += rx;
        sy += ry;
        n++;
    }
    if (gpio_get_level(TOUCH_PIN_IRQ) != 0) {
        return false; /* lifted during sampling */
    }

    int raw_x = (int)(sx / n);
    int raw_y = (int)(sy / n);
#if LCD_SWAP_XY
    /* Landscape: the panel's Y axis runs along the screen's X axis. */
    *x = map_range(raw_y, TOUCH_RAW_Y_MIN, TOUCH_RAW_Y_MAX, LCD_W);
    *y = map_range(raw_x, TOUCH_RAW_X_MIN, TOUCH_RAW_X_MAX, LCD_H);
#else
    *x = map_range(raw_x, TOUCH_RAW_X_MIN, TOUCH_RAW_X_MAX, LCD_W);
    *y = map_range(raw_y, TOUCH_RAW_Y_MIN, TOUCH_RAW_Y_MAX, LCD_H);
#endif
    if (LCD_MIRROR_X) *x = LCD_W - 1 - *x;
    if (LCD_MIRROR_Y) *y = LCD_H - 1 - *y;
    return true;
}
