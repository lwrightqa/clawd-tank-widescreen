/* buddy_ble.h — BLE Nordic UART service that the Claude desktop app connects to. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

/* Called with each chunk of bytes the desktop writes. Replies are sent with buddy_ble_send(). */
typedef void (*buddy_rx_cb_t)(const uint8_t *data, size_t len);

/* Advertises as `name` (it must start with "Claude" for the desktop's device picker). */
esp_err_t buddy_ble_init(const char *name, buddy_rx_cb_t rx_cb);

/* Sends bytes to the desktop as notifications on the TX characteristic.
 * Returns the number of bytes queued, or 0 when no subscribed link is up. */
size_t buddy_ble_send(const char *data, size_t len);

bool buddy_ble_link_up(void);
