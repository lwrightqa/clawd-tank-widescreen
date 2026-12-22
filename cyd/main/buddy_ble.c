/* buddy_ble.c — NimBLE peripheral with the Nordic UART Service (see buddy_ble.h).
 *
 * UUIDs from claude-desktop-buddy REFERENCE.md:
 *   service 6e400001-b5a3-f393-e0a9-e50e24dcca9e
 *   RX      6e400002-... (desktop writes here)
 *   TX      6e400003-... (device notifies here)
 * NimBLE takes 128-bit UUIDs least significant byte first.
 */
#include "buddy_ble.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/ble_uuid.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"

static const char *TAG = "buddy_ble";

static const ble_uuid128_t nus_svc_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x01, 0x00, 0x40, 0x6e);
static const ble_uuid128_t nus_rx_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x02, 0x00, 0x40, 0x6e);
static const ble_uuid128_t nus_tx_uuid = BLE_UUID128_INIT(
    0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0,
    0x93, 0xf3, 0xa3, 0xb5, 0x03, 0x00, 0x40, 0x6e);

static char device_name[32];
static buddy_rx_cb_t rx_callback;
static uint16_t tx_handle;
static uint16_t conn_handle = BLE_HS_CONN_HANDLE_NONE;
static bool tx_subscribed;

static int rx_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn;
    (void)attr;
    (void)arg;
    if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR) {
        return BLE_ATT_ERR_UNLIKELY;
    }
    uint8_t buf[128];
    uint16_t total = OS_MBUF_PKTLEN(ctxt->om);
    uint16_t off = 0;
    while (off < total) {
        uint16_t n = total - off;
        if (n > sizeof buf) {
            n = sizeof buf;
        }
        if (os_mbuf_copydata(ctxt->om, off, n, buf) != 0) {
            return BLE_ATT_ERR_UNLIKELY;
        }
        if (rx_callback) {
            rx_callback(buf, n);
        }
        off += n;
    }
    return 0;
}

static int tx_access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctxt, void *arg)
{
    (void)conn;
    (void)attr;
    (void)ctxt;
    (void)arg;
    /* TX is notify-only; the desktop does not read it. */
    return BLE_ATT_ERR_READ_NOT_PERMITTED;
}

static const struct ble_gatt_svc_def gatt_svcs[] = {
    {
        .type = BLE_GATT_SVC_TYPE_PRIMARY,
        .uuid = &nus_svc_uuid.u,
        .characteristics = (struct ble_gatt_chr_def[]) {
            {
                .uuid = &nus_rx_uuid.u,
                .access_cb = rx_access,
                .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP,
            },
            {
                .uuid = &nus_tx_uuid.u,
                .access_cb = tx_access,
                .val_handle = &tx_handle,
                .flags = BLE_GATT_CHR_F_NOTIFY,
            },
            { 0 },
        },
    },
    { 0 },
};

static void start_advertising(void);

static int gap_event(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status == 0) {
            conn_handle = event->connect.conn_handle;
            ESP_LOGI(TAG, "desktop connected");
        } else {
            start_advertising();
        }
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "desktop disconnected (reason %d)", event->disconnect.reason);
        conn_handle = BLE_HS_CONN_HANDLE_NONE;
        tx_subscribed = false;
        start_advertising();
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if (event->subscribe.attr_handle == tx_handle) {
            tx_subscribed = event->subscribe.cur_notify;
        }
        break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        start_advertising();
        break;
    default:
        break;
    }
    return 0;
}

static void start_advertising(void)
{
    struct ble_hs_adv_fields fields = {0};
    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.uuids128 = &nus_svc_uuid;
    fields.num_uuids128 = 1;
    fields.uuids128_is_complete = 1;
    if (ble_gap_adv_set_fields(&fields) != 0) {
        ESP_LOGE(TAG, "adv fields failed");
        return;
    }

    /* The name goes in the scan response, which has room for it. */
    struct ble_hs_adv_fields rsp = {0};
    rsp.name = (const uint8_t *)device_name;
    rsp.name_len = (uint8_t)strlen(device_name);
    rsp.name_is_complete = 1;
    ble_gap_adv_rsp_set_fields(&rsp);

    struct ble_gap_adv_params params = {0};
    params.conn_mode = BLE_GAP_CONN_MODE_UND;
    params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    int rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, BLE_HS_FOREVER, &params,
                               gap_event, NULL);
    if (rc != 0 && rc != BLE_HS_EALREADY) {
        ESP_LOGE(TAG, "adv start failed: %d", rc);
    }
}

static void on_sync(void)
{
    ble_hs_util_ensure_addr(0);
    start_advertising();
}

static void host_task(void *param)
{
    (void)param;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

esp_err_t buddy_ble_init(const char *name, buddy_rx_cb_t rx_cb)
{
    snprintf(device_name, sizeof device_name, "%s", name);
    rx_callback = rx_cb;

    esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        return err;
    }
    ble_hs_cfg.sync_cb = on_sync;
    ble_svc_gap_init();
    ble_svc_gatt_init();

    int rc = ble_gatts_count_cfg(gatt_svcs);
    if (rc == 0) {
        rc = ble_gatts_add_svcs(gatt_svcs);
    }
    if (rc != 0) {
        ESP_LOGE(TAG, "gatt setup failed: %d", rc);
        return ESP_FAIL;
    }
    ble_svc_gap_device_name_set(device_name);
    nimble_port_freertos_init(host_task);
    return ESP_OK;
}

size_t buddy_ble_send(const char *data, size_t len)
{
    if (conn_handle == BLE_HS_CONN_HANDLE_NONE || !tx_subscribed) {
        return 0;
    }
    uint16_t mtu = ble_att_mtu(conn_handle);
    size_t chunk = (mtu > 3) ? (size_t)(mtu - 3) : 20;
    size_t sent = 0;
    while (sent < len) {
        size_t n = len - sent;
        if (n > chunk) {
            n = chunk;
        }
        struct os_mbuf *om = ble_hs_mbuf_from_flat(data + sent, (uint16_t)n);
        if (!om) {
            break;
        }
        /* ble_gatts_notify_custom takes ownership of the mbuf. */
        if (ble_gatts_notify_custom(conn_handle, tx_handle, om) != 0) {
            break;
        }
        sent += n;
    }
    return sent;
}

bool buddy_ble_link_up(void)
{
    return conn_handle != BLE_HS_CONN_HANDLE_NONE;
}
