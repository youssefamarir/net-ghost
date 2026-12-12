#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_http_server.h"
void cyber_start(void);
void cyber_register(httpd_handle_t server);
void cyber_ethernet_frame(const uint8_t *frame, uint32_t length);
bool cyber_wifi_capturing(void);
void cyber_save_ble(const char *csv);
typedef struct {
    bool survey, ble_busy;
    int capture, seconds;
    uint32_t saved, dropped;
    char message[96];
} cyber_summary_t;
bool cyber_summary(cyber_summary_t *out);
bool cyber_command(const char *action, const char *bssid, int seconds);
