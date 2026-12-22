/* main.c — CYD (ESP32-2432S028R) Clawd Tank: shows Claude desktop status and answers
 * permission prompts by touch, over the hardware buddy BLE protocol.
 */
#include <stdio.h>
#include <string.h>

#include "buddy_ble.h"
#include "buddy_proto.h"
#include "display.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "touch.h"
#include "ui.h"

static const char *TAG = "main";

#define HEARTBEAT_TIMEOUT_US (30LL * 1000 * 1000) /* the desktop sends one about every 10 s */
#define FRAME_MS             150

static SemaphoreHandle_t state_lock;
static bp_t bp;
static unsigned seen_heartbeats;
static int64_t last_heartbeat_us;
static char answered_id[BP_STR]; /* prompt we already answered; hidden until the desktop moves on */

/* Runs in the BLE host task for each chunk the desktop writes. */
static void on_desktop_bytes(const uint8_t *data, size_t len)
{
    char reply[512];
    uint32_t uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);

    xSemaphoreTake(state_lock, portMAX_DELAY);
    size_t n = bp_rx(&bp, data, len, uptime_s, esp_get_free_heap_size(), reply, sizeof reply);
    if (bp.heartbeat_count != seen_heartbeats) {
        seen_heartbeats = bp.heartbeat_count;
        last_heartbeat_us = esp_timer_get_time();
    }
    if (!bp.has_prompt) {
        answered_id[0] = '\0';
    }
    xSemaphoreGive(state_lock);

    if (n > 0) {
        buddy_ble_send(reply, n);
    }
}

static void build_model(ui_model_t *m)
{
    memset(m, 0, sizeof *m);
    m->link_up = buddy_ble_link_up();

    xSemaphoreTake(state_lock, portMAX_DELAY);
    m->heartbeat_ok = bp.has_heartbeat &&
                      (esp_timer_get_time() - last_heartbeat_us) < HEARTBEAT_TIMEOUT_US;
    m->total = bp.total;
    m->running = bp.running;
    m->waiting = bp.waiting;
    m->tokens_today = bp.tokens_today;
    snprintf(m->msg, sizeof m->msg, "%s", bp.msg);
    m->n_entries = bp.n_entries;
    for (int i = 0; i < bp.n_entries; i++) {
        snprintf(m->entries[i], sizeof m->entries[i], "%s", bp.entries[i]);
    }
    snprintf(m->prompt_tool, sizeof m->prompt_tool, "%s", bp.prompt_tool);
    snprintf(m->prompt_hint, sizeof m->prompt_hint, "%s", bp.prompt_hint);
    m->show_prompt = m->link_up && bp.has_prompt && strcmp(bp.prompt_id, answered_id) != 0;
    xSemaphoreGive(state_lock);
}

/* Send "once" or "deny" for the current prompt. Returns true if the reply was queued. */
static bool send_decision(bool approve)
{
    char id[BP_STR];
    char reply[128];

    xSemaphoreTake(state_lock, portMAX_DELAY);
    bool has = bp.has_prompt;
    snprintf(id, sizeof id, "%s", bp.prompt_id);
    xSemaphoreGive(state_lock);
    if (!has) {
        return false;
    }

    size_t n = bp_permission_reply(id, approve, reply, sizeof reply);
    if (n == 0 || buddy_ble_send(reply, n) == 0) {
        ESP_LOGW(TAG, "decision not sent (no subscribed link)");
        return false;
    }

    xSemaphoreTake(state_lock, portMAX_DELAY);
    snprintf(answered_id, sizeof answered_id, "%s", id);
    xSemaphoreGive(state_lock);
    ESP_LOGI(TAG, "%s sent for %s", approve ? "approve" : "deny", id);
    return true;
}

static void ui_task(void *arg)
{
    (void)arg;
    bool was_pressed = false;
    ui_model_t m;

    for (;;) {
        int x = 0, y = 0;
        bool pressed = cyd_touch_read(&x, &y);

        build_model(&m);
        if (pressed && !was_pressed && m.show_prompt &&
            y >= UI_BTN_Y0 && y < UI_BTN_Y1) {
            if (x >= UI_DENY_X0 && x < UI_DENY_X1) {
                send_decision(false);
            } else if (x >= UI_APPROVE_X0 && x < UI_APPROVE_X1) {
                send_decision(true);
            }
            build_model(&m);
        }
        was_pressed = pressed;

        display_draw_frame(ui_render_strip, &m);
        vTaskDelay(pdMS_TO_TICKS(FRAME_MS));
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    state_lock = xSemaphoreCreateMutex();

    /* Advertised as Claude-CYD-XXXX so the desktop's device picker shows it. */
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_BT);
    char name[24];
    snprintf(name, sizeof name, "Claude-CYD-%02X%02X", mac[4], mac[5]);
    bp_init(&bp, name);

    ESP_ERROR_CHECK(display_init());
    ESP_ERROR_CHECK(cyd_touch_init());
    ESP_ERROR_CHECK(buddy_ble_init(name, on_desktop_bytes));

    ESP_LOGI(TAG, "%s ready", name);
    xTaskCreate(ui_task, "ui", 4096, NULL, 5, NULL);
}
