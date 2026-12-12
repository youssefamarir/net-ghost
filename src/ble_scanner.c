#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "buster.h"
#include "cyber.h"
#include "json.h"

#define MAX_DEVICES 20
typedef struct { uint8_t addr[6], type; int rssi; unsigned seen; char name[25]; } device_t;
static device_t devices[MAX_DEVICES];
static unsigned count, packets;
static volatile bool busy, ready, host_running;
static uint8_t own_type;
static TaskHandle_t worker;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static char status[80] = "Ready for an 8-second passive scan";
extern bool ble_host_ready(void);

static void synced(void)
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &own_type);
    ready = true;
}

static void observer_host(void *arg)
{
    (void)arg;
    nimble_port_run();
    host_running = false;
    nimble_port_freertos_deinit();
}

static int discovered(struct ble_gap_event *event, void *arg)
{
    (void)arg;
    if (event->type == BLE_GAP_EVENT_DISC_COMPLETE) {
        if (worker) xTaskNotifyGive(worker);
        return 0;
    }
    if (event->type != BLE_GAP_EVENT_DISC) return 0;
    const struct ble_gap_disc_desc *report = &event->disc;
    struct ble_hs_adv_fields fields;
    bool parsed = ble_hs_adv_parse_fields(&fields, report->data, report->length_data) == 0;
    portENTER_CRITICAL(&lock);
    packets++;
    unsigned index = 0;
    while (index < count &&
           (memcmp(devices[index].addr, report->addr.val, 6) || devices[index].type != report->addr.type)) index++;
    if (index == count && count < MAX_DEVICES) {
        memset(&devices[count], 0, sizeof(devices[count]));
        memcpy(devices[count].addr, report->addr.val, 6);
        devices[count].type = report->addr.type;
        count++;
    }
    if (index < count) {
        device_t *device = &devices[index];
        device->rssi = report->rssi;
        device->seen++;
        if (parsed && fields.name && fields.name_len) {
            unsigned length = fields.name_len < sizeof(device->name) - 1 ? fields.name_len : sizeof(device->name) - 1;
            for (unsigned i = 0; i < length; i++) {
                uint8_t c = fields.name[i];
                device->name[i] = c >= 32 && c < 127 ? c : '?';
            }
            device->name[length] = 0;
        }
    }
    portEXIT_CRITICAL(&lock);
    return 0;
}

static void scan_task(void *arg)
{
    (void)arg;
    // Let the HTTP caller finish and release its temporary buffers first.
    vTaskDelay(pdMS_TO_TICKS(200));
    bool owned = !cfg.ble;
    bool initialized = false;
    if (owned) {
        if (nimble_port_init() != ESP_OK) {
            snprintf(status, sizeof(status), "Bluetooth could not allocate enough memory.");
            goto finished;
        }
        initialized = true;
        ready = false;
        ble_hs_cfg.sync_cb = synced;
        ble_hs_cfg.reset_cb = NULL;
        host_running = true;
        nimble_port_freertos_init(observer_host);
    }
    int64_t deadline = now_ms() + 5000;
    while (!(owned ? ready : ble_host_ready()) && now_ms() < deadline)
        vTaskDelay(pdMS_TO_TICKS(50));
    if (!(owned ? ready : ble_host_ready()) ||
        ble_hs_id_infer_auto(0, &own_type)) {
        snprintf(status, sizeof(status), "Bluetooth host did not become ready.");
        goto release;
    }
    struct ble_gap_disc_params params = { .passive = 1, .itvl = 160, .window = 80, .filter_duplicates = 0 };
    if (ble_gap_disc(own_type, 8000, &params, discovered, NULL)) {
        snprintf(status, sizeof(status), "Another Bluetooth procedure is active.");
        goto release;
    }
    snprintf(status, sizeof(status), "Listening to BLE advertisements");
    if (!ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(12000))) {
        ble_gap_disc_cancel();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
    }
    snprintf(status, sizeof(status), "%u devices / %u advertisements", count, packets);
release:
    if (owned && initialized) {
        if (nimble_port_stop() == 0) {
            for (unsigned i = 0; host_running && i < 20; i++) vTaskDelay(pdMS_TO_TICKS(10));
            nimble_port_deinit();
        }
        ready = false;
    }
    char *csv = malloc(3072);
    if (csv) {
        size_t used = snprintf(csv, 3072, "address,address_type,rssi_dbm,advertisements,name\n");
        for (unsigned i = 0; i < count && used < 2800; i++) {
            device_t *d = &devices[i];
            char name[60]; unsigned at = 0;
            for (const char *p = d->name; *p && at < sizeof(name) - 3; p++) {
                if (*p == '"') name[at++] = '"';
                name[at++] = *p;
            }
            name[at] = 0;
            used += snprintf(csv + used, 3072 - used,
                "%02X:%02X:%02X:%02X:%02X:%02X,%u,%d,%u,\"'%s\"\n",
                d->addr[5], d->addr[4], d->addr[3], d->addr[2], d->addr[1], d->addr[0],
                d->type, d->rssi, d->seen, name);
        }
        cyber_save_ble(csv);
        free(csv);
    }
finished:
    ESP_LOGI("ble_scan", "%s; heap %u", status, (unsigned)esp_get_free_heap_size());
    portENTER_CRITICAL(&lock);
    busy = false;
    worker = NULL;
    portEXIT_CRITICAL(&lock);
    vTaskDelete(NULL);
}

bool ble_scan_start(void)
{
    portENTER_CRITICAL(&lock);
    if (busy) { portEXIT_CRITICAL(&lock); return false; }
    busy = true;
    count = packets = 0;
    memset(devices, 0, sizeof(devices));
    portEXIT_CRITICAL(&lock);
    snprintf(status, sizeof(status), "Starting BLE observer");
    if (xTaskCreate(scan_task, "ble_scan", 5120, NULL, 2, &worker) != pdPASS) {
        busy = false;
        snprintf(status, sizeof(status), "Not enough memory to start BLE scan.");
        return false;
    }
    return true;
}

bool ble_scan_busy(void) { return busy; }

int ble_scan_json(char *out, size_t size)
{
    if (size < 200) return 0;
    char escaped[170];
    json_esc(escaped, sizeof(escaped), status);
    size_t used = snprintf(out, size, "{\"busy\":%s,\"message\":\"%s\",\"packets\":%u,\"devices\":[",
                           busy ? "true" : "false", escaped, packets);
    for (unsigned i = 0; i < count && used < size - 200; i++) {
        device_t d;
        portENTER_CRITICAL(&lock);
        d = devices[i];
        portEXIT_CRITICAL(&lock);
        char name[60]; json_esc(name, sizeof(name), d.name);
        used += snprintf(out + used, size - used,
            "%s{\"address\":\"%02X:%02X:%02X:%02X:%02X:%02X\",\"type\":%u,\"rssi\":%d,\"seen\":%u,\"name\":\"%s\"}",
            i ? "," : "", d.addr[5], d.addr[4], d.addr[3], d.addr[2], d.addr[1], d.addr[0],
            d.type, d.rssi, d.seen, name);
    }
    used += snprintf(out + used, size - used, "]}");
    return used;
}
