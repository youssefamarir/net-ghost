#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_system.h"
#include "buster.h"

static bool extended_running;
static esp_err_t response(esp_http_client_event_t *event);

static bool request(const char *path, esp_http_client_method_t method,
                    const char *body, int expected, int minimum)
{
    char url[180];
    snprintf(url, sizeof(url), "http://127.0.0.1%s", path);
    int bytes = 0;
    esp_http_client_config_t cfg = {
        .url = url, .method = method, .timeout_ms = 8000,
        .buffer_size = 512, .buffer_size_tx = 512,
        .event_handler = response, .user_data = &bytes,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (body && client) {
        esp_http_client_set_header(client, "Content-Type", "text/plain");
        esp_http_client_set_post_field(client, body, strlen(body));
    }
    esp_err_t result = client ? esp_http_client_perform(client) : ESP_ERR_NO_MEM;
    int status = client ? esp_http_client_get_status_code(client) : 0;
    bool ok = result == ESP_OK && status == expected && bytes >= minimum;
    if (ok) ESP_LOGI("selfcheck", "%s PASS: HTTP %d, %d bytes", path, status, bytes);
    else ESP_LOGE("selfcheck", "%s FAIL: %s, HTTP %d, %d bytes",
                  path, esp_err_to_name(result), status, bytes);
    if (client) esp_http_client_cleanup(client);
    return ok;
}

static esp_err_t response(esp_http_client_event_t *event)
{
    if (event->event_id == HTTP_EVENT_ON_DATA)
        *(int *)event->user_data += event->data_len;
    return ESP_OK;
}

static void check_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(3000));
    const char *paths[] = {"/api/sensors", "/api/status", "/", "/api/cyber", "/api/files"};
    const int minimum_bytes[] = {100, 1000, 10000, 250, 2};
    for (unsigned i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        char url[64];
        snprintf(url, sizeof(url), "http://127.0.0.1%s", paths[i]);
        int bytes = 0;
        esp_http_client_config_t cfg = {
            .url = url, .timeout_ms = 5000, .buffer_size = 512,
            .buffer_size_tx = 512, .event_handler = response, .user_data = &bytes,
        };
        esp_http_client_handle_t client = esp_http_client_init(&cfg);
        esp_err_t result = client ? esp_http_client_perform(client) : ESP_ERR_NO_MEM;
        int status = client ? esp_http_client_get_status_code(client) : 0;
        bool ok = result == ESP_OK && status == 200 && bytes >= minimum_bytes[i];
        if (ok) ESP_LOGI("selfcheck", "%s PASS: HTTP %d, %d bytes", paths[i], status, bytes);
        else ESP_LOGE("selfcheck", "%s failed: %s, HTTP %d, %d bytes",
                      paths[i], esp_err_to_name(result), status, bytes);
        if (client) esp_http_client_cleanup(client);
    }
    vTaskDelete(NULL);
}

void local_api_check_start(void)
{
    if (xTaskCreate(check_task, "api_check", 4096, NULL, 1, NULL) != pdPASS)
        ESP_LOGW("selfcheck", "Not enough RAM to run the local API check");
}

static uint32_t little32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 |
           (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static void verify_files(void)
{
    DIR *directory = opendir("/data");
    struct dirent *entry;
    while (directory && (entry = readdir(directory))) {
        if (!strstr(entry->d_name, ".pcap") && strcmp(entry->d_name, "wifi-survey.csv") &&
            strcmp(entry->d_name, "ble-latest.csv")) continue;
        char path[96], url[128];
        snprintf(path, sizeof(path), "/data/%s", entry->d_name);
        struct stat info;
        if (stat(path, &info)) continue;
        FILE *file = fopen(path, "rb");
        if (!file) continue;
        bool ok = true;
        unsigned records = 0;
        if (strstr(entry->d_name, ".pcap")) {
            uint8_t header[24], packet[16];
            ok = fread(header, 1, 24, file) == 24 && little32(header) == 0xa1b2c3d4 &&
                 little32(header + 16) == 512 &&
                 (little32(header + 20) == 127 || little32(header + 20) == 1);
            while (ok && ftell(file) < info.st_size) {
                ok = fread(packet, 1, 16, file) == 16 && little32(packet + 4) < 1000000 &&
                     little32(packet + 8) <= 512 && little32(packet + 8) <= little32(packet + 12);
                uint32_t remaining = ok ? little32(packet + 8) : 0;
                uint8_t discard[128];
                while (ok && remaining) {
                    size_t chunk = remaining < sizeof(discard) ? remaining : sizeof(discard);
                    ok = fread(discard, 1, chunk, file) == chunk;
                    remaining -= chunk;
                }
                if (ok) records++;
            }
        } else ok = info.st_size > 40;
        fclose(file);
        if (ok) ESP_LOGI("selfcheck", "%s format PASS: %ld bytes, %u packet records",
                         entry->d_name, (long)info.st_size, records);
        else ESP_LOGE("selfcheck", "%s format FAIL", entry->d_name);
        snprintf(url, sizeof(url), "/api/file?name=%s", entry->d_name);
        request(url, HTTP_METHOD_GET, NULL, 200, info.st_size);
    }
    if (directory) closedir(directory);
}

static void extended_task(void *arg)
{
    (void)arg;
    ESP_LOGI("selfcheck", "Starting local cyberdeck checks; no external targets are contacted");
    request("/api/cyber", HTTP_METHOD_GET, NULL, 200, 250);
    request("/api/cyber?action=survey-on", HTTP_METHOD_POST, NULL, 200, 2);
    vTaskDelay(pdMS_TO_TICKS(9000));
    request("/api/cyber?action=survey-off", HTTP_METHOD_POST, NULL, 200, 2);
    if (request("/api/cyber?action=capture-wifi&seconds=5", HTTP_METHOD_POST, NULL, 200, 2))
        vTaskDelay(pdMS_TO_TICKS(6500));
    request("/api/cyber", HTTP_METHOD_GET, NULL, 200, 250);
    request("/api/files", HTTP_METHOD_GET, NULL, 200, 2);
    verify_files();
    request("/api/file?name=..%2Foutside", HTTP_METHOD_GET, NULL, 400, 1);
    request("/api/sequence", HTTP_METHOD_POST, "unsupported localhost", 400, 1);
    request("/api/sequence", HTTP_METHOD_POST, "port 127.0.0.1:80", 200, 2);
    vTaskDelay(pdMS_TO_TICKS(2000));
    request("/api/cyber?action=ble-scan", HTTP_METHOD_POST, NULL, 200, 2);
    ESP_LOGI("selfcheck", "Local checks complete; BLE scan continues, heap %u",
             (unsigned)esp_get_free_heap_size());
    extended_running = false;
    vTaskDelete(NULL);
}

void local_console_poll(void)
{
    static bool initialized;
    static char command[32];
    static unsigned used;
    if (!initialized) {
        int flags = fcntl(STDIN_FILENO, F_GETFL, 0);
        if (flags >= 0) fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);
        initialized = true;
    }
    char input[32];
    int length = read(STDIN_FILENO, input, sizeof(input));
    for (int i = 0; i < length; i++) {
        if (input[i] == '\r' || input[i] == '\n') {
            command[used] = 0;
            if (!strcmp(command, "cybercheck") && !extended_running) {
                extended_running = true;
                if (xTaskCreate(extended_task, "cyber_check", 5120, NULL, 1, NULL) != pdPASS)
                    extended_running = false;
            } else if (!strcmp(command, "check")) local_api_check_start();
            else if (!strcmp(command, "files")) verify_files();
            else if (!strcmp(command, "ble")) {
                extern bool ble_scan_start(void);
                ble_scan_start();
            }
            used = 0;
        } else if (used < sizeof(command) - 1) command[used++] = input[i];
    }
}
