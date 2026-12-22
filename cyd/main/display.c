/* display.c — see display.h.
 *
 * The ILI9341 is driven directly over the ESP-IDF panel IO API, so the build needs no
 * extra managed component. Pixels go out big-endian, so each strip is byte-swapped
 * before it is sent.
 */
#include "display.h"

#include "board_cyd.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "display";

/* ILI9341 registers used here. */
#define ILI_SWRESET  0x01
#define ILI_SLPOUT   0x11
#define ILI_DISPON   0x29
#define ILI_CASET    0x2A
#define ILI_PASET    0x2B
#define ILI_RAMWR    0x2C
#define ILI_MADCTL   0x36
#define ILI_PIXFMT   0x3A

static esp_lcd_panel_io_handle_t io;
static SemaphoreHandle_t tx_done;
static uint16_t *strip;

/* Called by the SPI driver when a strip has left the buffer. */
static bool on_color_trans_done(esp_lcd_panel_io_handle_t handle,
                                esp_lcd_panel_io_event_data_t *edata, void *user_ctx)
{
    (void)handle;
    (void)edata;
    (void)user_ctx;
    BaseType_t higher = pdFALSE;
    xSemaphoreGiveFromISR(tx_done, &higher);
    return higher == pdTRUE;
}

static void cmd(uint8_t c)
{
    esp_lcd_panel_io_tx_param(io, c, NULL, 0);
}

static void cmd_data(uint8_t c, const uint8_t *data, size_t len)
{
    esp_lcd_panel_io_tx_param(io, c, data, len);
}

/* MADCTL: MV swaps X and Y for landscape; BGR matches most CYD panels. */
static uint8_t madctl_value(void)
{
    uint8_t v = 0x08; /* BGR */
#if LCD_SWAP_XY
    v |= 0x20; /* MV */
#endif
    if (LCD_MIRROR_X) v |= 0x40; /* MX */
    if (LCD_MIRROR_Y) v |= 0x80; /* MY */
    return v;
}

esp_err_t display_init(void)
{
    /* Backlight on. */
    gpio_reset_pin(LCD_PIN_BL);
    gpio_set_direction(LCD_PIN_BL, GPIO_MODE_OUTPUT);
    gpio_set_level(LCD_PIN_BL, 1);

    spi_bus_config_t bus = {
        .mosi_io_num = LCD_PIN_MOSI,
        .miso_io_num = LCD_PIN_MISO,
        .sclk_io_num = LCD_PIN_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_W * LCD_STRIP_ROWS * 2,
    };
    esp_err_t err = spi_bus_initialize(LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (err != ESP_OK) {
        return err;
    }

    tx_done = xSemaphoreCreateBinary();
    strip = heap_caps_malloc(LCD_W * LCD_STRIP_ROWS * sizeof(uint16_t), MALLOC_CAP_DMA);
    if (!tx_done || !strip) {
        ESP_LOGE(TAG, "out of memory for the strip buffer");
        return ESP_ERR_NO_MEM;
    }

    esp_lcd_panel_io_spi_config_t io_cfg = {
        .dc_gpio_num = LCD_PIN_DC,
        .cs_gpio_num = LCD_PIN_CS,
        .pclk_hz = LCD_PIXEL_CLOCK_HZ,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 4,
        .on_color_trans_done = on_color_trans_done,
    };
    err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_SPI_HOST, &io_cfg, &io);
    if (err != ESP_OK) {
        return err;
    }

    cmd(ILI_SWRESET);
    vTaskDelay(pdMS_TO_TICKS(150));
    cmd(ILI_SLPOUT);
    vTaskDelay(pdMS_TO_TICKS(120));
    uint8_t pixfmt = 0x55; /* 16 bits per pixel */
    cmd_data(ILI_PIXFMT, &pixfmt, 1);
    uint8_t madctl = madctl_value();
    cmd_data(ILI_MADCTL, &madctl, 1);
    cmd(ILI_DISPON);
    vTaskDelay(pdMS_TO_TICKS(20));

    ESP_LOGI(TAG, "ILI9341 %dx%d up (MADCTL 0x%02X)", LCD_W, LCD_H, madctl);
    return ESP_OK;
}

static void set_window(int x0, int y0, int x1, int y1)
{
    uint8_t col[4] = { x0 >> 8, x0 & 0xFF, x1 >> 8, x1 & 0xFF };
    uint8_t row[4] = { y0 >> 8, y0 & 0xFF, y1 >> 8, y1 & 0xFF };
    cmd_data(ILI_CASET, col, sizeof col);
    cmd_data(ILI_PASET, row, sizeof row);
}

void display_draw_frame(display_render_fn render, void *ctx)
{
    for (int y0 = 0; y0 < LCD_H; y0 += LCD_STRIP_ROWS) {
        int rows = (LCD_H - y0 < LCD_STRIP_ROWS) ? (LCD_H - y0) : LCD_STRIP_ROWS;
        render(strip, y0, rows, ctx);

        /* Big-endian on the wire. */
        size_t words = (size_t)LCD_W * (size_t)rows;
        for (size_t i = 0; i < words; i++) {
            uint16_t p = strip[i];
            strip[i] = (uint16_t)((p >> 8) | (p << 8));
        }

        set_window(0, y0, LCD_W - 1, y0 + rows - 1);
        esp_lcd_panel_io_tx_color(io, ILI_RAMWR, strip, words * sizeof(uint16_t));
        /* Wait until the SPI driver is done with the buffer before reusing it. */
        xSemaphoreTake(tx_done, portMAX_DELAY);
    }
}
