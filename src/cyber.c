#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_random.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_spiffs.h"
#include "esp_wifi.h"
#include "buster.h"
#include "cyber.h"
#include "json.h"
#include "pcap_file.h"

#define SNAPSHOT 512
#define MAX_CAPTURE (2 * 1024 * 1024)
enum { CAP_NONE, CAP_ETH, CAP_WIFI };
typedef struct {
    uint32_t generation, seconds, micros, original;
    uint16_t length;
    uint8_t kind;
    uint8_t bytes[SNAPSHOT];
} frame_t;

static SemaphoreHandle_t files_lock;
static QueueHandle_t frames;
static portMUX_TYPE rx_lock = portMUX_INITIALIZER_UNLOCKED;
static bool mounted;
static volatile bool survey, script_running, monitoring;
static volatile int capture_kind;
static uint32_t generation, dropped, saved, capture_bytes, deauth, disassoc, probes;
static uint8_t bssid_filter[6];
static bool filter_set;
static FILE *capture;
static char capture_name[48], message[96] = "Ready", script_message[96] = "No sequence running";
static int64_t capture_until, last_survey;
static char script_text[1025];

extern bool ble_scan_start(void);
extern bool ble_scan_busy(void);
extern int ble_scan_json(char *out, size_t size);
extern bool tool_try_start(const char *type, const char *argument);

static bool valid_filename(const char *name)
{
    size_t length = strlen(name);
    if (!length || length > 63 || strstr(name, "..")) return false;
    for (size_t i = 0; i < length; i++)
        if (!isalnum((unsigned char)name[i]) && name[i] != '-' && name[i] != '_' && name[i] != '.')
            return false;
    return true;
}

static void set_message(const char *text)
{
    snprintf(message, sizeof(message), "%s", text);
}

static void stop_capture_locked(void)
{
    portENTER_CRITICAL(&rx_lock);
    capture_kind = CAP_NONE;
    portEXIT_CRITICAL(&rx_lock);
    if (capture) { fclose(capture); capture = NULL; }
}

bool cyber_wifi_capturing(void)
{
    portENTER_CRITICAL(&rx_lock);
    bool active = capture_kind == CAP_WIFI;
    portEXIT_CRITICAL(&rx_lock);
    return active;
}

static void enqueue_frame(int kind, const uint8_t *data, uint32_t length,
                          int rssi, int channel)
{
    frame_t frame;
    uint8_t selected[6];
    bool selected_set;
    portENTER_CRITICAL(&rx_lock);
    bool wanted = capture_kind == kind;
    frame.generation = generation;
    selected_set = filter_set;
    memcpy(selected, bssid_filter, sizeof(selected));
    portEXIT_CRITICAL(&rx_lock);
    if (!wanted || !frames) return;
    if (kind == CAP_WIFI && selected_set) {
        if (length < 24 ||
            (memcmp(data + 4, selected, 6) && memcmp(data + 10, selected, 6) &&
             memcmp(data + 16, selected, 6))) return;
    }
    struct timeval timestamp;
    gettimeofday(&timestamp, NULL);
    frame.kind = kind;
    frame.seconds = timestamp.tv_sec;
    frame.micros = timestamp.tv_usec;
    unsigned prefix = kind == CAP_WIFI ? 13 : 0;
    frame.original = length + prefix;
    frame.length = frame.original > SNAPSHOT ? SNAPSHOT : frame.original;
    if (prefix) {
        memset(frame.bytes, 0, prefix);
        frame.bytes[2] = 13;
        frame.bytes[4] = 0x28; // Radiotap channel and antenna signal.
        unsigned frequency = channel == 14 ? 2484 : 2407 + 5 * channel;
        frame.bytes[8] = frequency; frame.bytes[9] = frequency >> 8;
        frame.bytes[10] = 0x80; // 2.4 GHz band.
        frame.bytes[12] = (int8_t)rssi;
        unsigned type = (data[0] >> 2) & 3, subtype = data[0] >> 4;
        portENTER_CRITICAL(&rx_lock);
        if (generation == frame.generation) {
            if (type == 0 && subtype == 12) deauth++;
            if (type == 0 && subtype == 10) disassoc++;
            if (type == 0 && subtype == 4) probes++;
        }
        portEXIT_CRITICAL(&rx_lock);
    }
    memcpy(frame.bytes + prefix, data, frame.length - prefix);
    if (xQueueSend(frames, &frame, 0) != pdTRUE) {
        portENTER_CRITICAL(&rx_lock);
        if (generation == frame.generation) dropped++;
        portEXIT_CRITICAL(&rx_lock);
    }
}

void cyber_ethernet_frame(const uint8_t *frame, uint32_t length)
{
    if (length >= 14) enqueue_frame(CAP_ETH, frame, length, 0, 0);
}

static void wifi_frame(void *buffer, wifi_promiscuous_pkt_type_t type)
{
    if (type == WIFI_PKT_MISC) return;
    const wifi_promiscuous_pkt_t *packet = buffer;
    if (packet->rx_ctrl.rx_state || packet->rx_ctrl.sig_len < 14) return;
    // ESP-IDF sig_len includes the four FCS bytes; Radiotap here omits them.
    enqueue_frame(CAP_WIFI, packet->payload, packet->rx_ctrl.sig_len - 4,
                  packet->rx_ctrl.rssi, packet->rx_ctrl.channel);
}

static void csv_text(FILE *file, const char *text)
{
    fputc('"', file);
    if (*text == '=' || *text == '+' || *text == '-' || *text == '@') fputc('\'', file);
    for (; *text; text++) {
        if (*text == '"') fputc('"', file);
        fputc((unsigned char)*text < 0x20 ? ' ' : *text, file);
    }
    fputc('"', file);
}

static void log_survey(void)
{
    if (!survey || !g.scan_ms || g.scan_ms == last_survey) return;
    ap_rec_t points[MAX_APS];
    bst_lock();
    int count = g.ap_count;
    memcpy(points, g.aps, sizeof(points));
    int64_t scan = g.scan_ms;
    bst_unlock();
    xSemaphoreTake(files_lock, portMAX_DELAY);
    if (!survey) { xSemaphoreGive(files_lock); return; }
    struct stat existing;
    bool new_file = stat("/data/wifi-survey.csv", &existing) != 0;
    if (!new_file && existing.st_size >= MAX_CAPTURE) {
        survey = false;
        set_message("Survey reached 2 MB. Download and delete it to start a new log.");
    } else {
        FILE *file = fopen("/data/wifi-survey.csv", "a");
        if (file) {
            if (new_file) fputs("epoch_s,uptime_ms,ssid,bssid,channel,rssi_dbm,security\n", file);
            time_t epoch = time(NULL);
            for (int i = 0; i < count; i++) {
                fprintf(file, "%ld,%lld,", (long)(epoch > 1600000000 ? epoch : 0), (long long)scan);
                csv_text(file, points[i].ssid);
                fprintf(file, ",%s,%u,%d,%s\n", points[i].bssid, points[i].chan, points[i].rssi, points[i].auth);
            }
            if (ferror(file)) { survey = false; set_message("Survey write failed. Check free storage."); }
            fclose(file);
        } else { survey = false; set_message("Could not open the survey log."); }
    }
    last_survey = scan;
    xSemaphoreGive(files_lock);
}

static void writer_task(void *arg)
{
    (void)arg;
    frame_t frame;
    for (;;) {
        if (xQueueReceive(frames, &frame, pdMS_TO_TICKS(100)) == pdTRUE) {
            xSemaphoreTake(files_lock, portMAX_DELAY);
            if (capture && frame.generation == generation && frame.kind == capture_kind) {
                if (capture_bytes + 16 + frame.length > MAX_CAPTURE) {
                    stop_capture_locked();
                    set_message("Capture reached its 2 MB limit.");
                    xSemaphoreGive(files_lock);
                    continue;
                }
                bool ok = pcap_record(capture, frame.seconds, frame.micros,
                                      frame.bytes, frame.length, frame.original);
                if (ok) {
                    saved++;
                    capture_bytes += 16 + frame.length;
                    if (saved % 16 == 0 && fflush(capture)) ok = false;
                }
                if (!ok || capture_bytes >= MAX_CAPTURE) {
                    stop_capture_locked();
                    set_message(ok ? "Capture reached its 2 MB limit." : "Capture write failed. Check storage.");
                }
            }
            xSemaphoreGive(files_lock);
        }
        if (capture_kind && now_ms() >= capture_until) {
            xSemaphoreTake(files_lock, portMAX_DELAY);
            stop_capture_locked();
            set_message("Capture saved.");
            xSemaphoreGive(files_lock);
        }
        if (monitoring && !cyber_wifi_capturing()) {
            esp_wifi_set_promiscuous(false);
            monitoring = false;
        }
        log_survey();
        if (survey && !g.scanning && !cyber_wifi_capturing() && now_ms() - g.scan_ms > 15000)
            wifi_scan_start();
    }
}

static bool begin_capture(int kind, const char *filter, int seconds)
{
    if (!mounted || !frames || seconds < 5 || seconds > 300 || g.scanning || ble_scan_busy()) {
        set_message("Storage unavailable, radio scan in progress, or invalid duration.");
        return false;
    }
    uint8_t selected[6] = {0};
    if (*filter) {
        unsigned values[6]; char extra;
        if (sscanf(filter, "%2x:%2x:%2x:%2x:%2x:%2x%c", &values[0], &values[1],
                   &values[2], &values[3], &values[4], &values[5], &extra) != 6) {
            set_message("Choose a valid BSSID.");
            return false;
        }
        for (int i = 0; i < 6; i++) selected[i] = values[i];
    }
    if (kind == CAP_WIFI) {
        uint8_t channel; wifi_second_chan_t secondary;
        if (esp_wifi_get_channel(&channel, &secondary) != ESP_OK) return false;
        bst_lock();
        bool wrong_channel = false;
        for (int i = 0; i < g.ap_count; i++)
            if (!strcasecmp(filter, g.aps[i].bssid) && g.aps[i].chan != channel) wrong_channel = true;
        bst_unlock();
        if (wrong_channel) {
            set_message("Join that Wi-Fi network first; capture stays on the active channel.");
            return false;
        }
        wifi_promiscuous_filter_t mask = {
            .filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA | WIFI_PROMIS_FILTER_MASK_CTRL,
        };
        esp_wifi_set_promiscuous_filter(&mask);
        esp_wifi_set_promiscuous_rx_cb(wifi_frame);
    }
    xSemaphoreTake(files_lock, portMAX_DELAY);
    if (capture_kind) { set_message("Stop the current capture first."); xSemaphoreGive(files_lock); return false; }
    size_t total, used;
    if (esp_spiffs_info("storage", &total, &used) != ESP_OK || total - used < 128 * 1024) {
        set_message("Free at least 128 KB of internal storage.");
        xSemaphoreGive(files_lock); return false;
    }
    snprintf(capture_name, sizeof(capture_name), "%s-%08lx.pcap",
             kind == CAP_WIFI ? "wifi" : "ethernet", (unsigned long)esp_random());
    char path[80]; snprintf(path, sizeof(path), "/data/%s", capture_name);
    capture = fopen(path, "wb");
    if (!capture || !pcap_header(capture, kind == CAP_WIFI ? 127 : 1, SNAPSHOT)) {
        if (capture) fclose(capture);
        capture = NULL; set_message("Could not create the capture file.");
        xSemaphoreGive(files_lock); return false;
    }
    portENTER_CRITICAL(&rx_lock);
    generation++; capture_kind = kind; filter_set = *filter != 0;
    memcpy(bssid_filter, selected, sizeof(selected));
    saved = dropped = deauth = disassoc = probes = 0;
    portEXIT_CRITICAL(&rx_lock);
    capture_bytes = 24;
    capture_until = now_ms() + seconds * 1000LL;
    set_message("Capture running on the current interface.");
    xSemaphoreGive(files_lock);
    if (kind == CAP_WIFI && esp_wifi_set_promiscuous(true) != ESP_OK) {
        xSemaphoreTake(files_lock, portMAX_DELAY);
        stop_capture_locked(); set_message("Wi-Fi monitor mode could not start.");
        xSemaphoreGive(files_lock); return false;
    }
    monitoring = kind == CAP_WIFI;
    return true;
}

void cyber_save_ble(const char *csv)
{
    if (!mounted) return;
    xSemaphoreTake(files_lock, portMAX_DELAY);
    FILE *file = fopen("/data/ble-latest.csv", "w");
    if (file) { fputs(csv, file); fclose(file); }
    xSemaphoreGive(files_lock);
}

static bool query(httpd_req_t *req, const char *key, char *out, size_t size)
{
    char url[256];
    out[0] = 0;
    if (httpd_req_get_url_query_str(req, url, sizeof(url)) != ESP_OK) return false;
    if (httpd_query_key_value(url, key, out, size) != ESP_OK) return false;
    char *write = out;
    for (char *read = out; *read; read++) {
        if (*read == '%' && isxdigit((unsigned char)read[1]) && isxdigit((unsigned char)read[2])) {
            char pair[3] = {read[1], read[2], 0};
            *write++ = strtoul(pair, NULL, 16); read += 2;
        } else *write++ = *read == '+' ? ' ' : *read;
    }
    *write = 0;
    return true;
}

static esp_err_t reject(httpd_req_t *req, const char *status, const char *text)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, text);
}

static esp_err_t status_handler(httpd_req_t *req)
{
    char *json = malloc(4608);
    if (!json) return httpd_resp_send_500(req);
    // Serialize BLE results directly into the response buffer. A 3.5 KB local
    // array left too little HTTP-task stack for Wi-Fi calls after a full scan.
    char escaped[200], script[200];
    xSemaphoreTake(files_lock, portMAX_DELAY);
    json_esc(escaped, sizeof(escaped), message);
    json_esc(script, sizeof(script), script_message);
    size_t total = 0, used = 0;
    if (mounted) esp_spiffs_info("storage", &total, &used);
    uint8_t channel = 0; wifi_second_chan_t secondary;
    esp_wifi_get_channel(&channel, &secondary);
    int n = snprintf(json, 4608,
        "{\"storage\":%s,\"used\":%u,\"total\":%u,\"survey\":%s,\"capture\":%d,"
        "\"file\":\"%s\",\"saved\":%u,\"dropped\":%u,\"bytes\":%u,\"deauth\":%u,"
        "\"disassoc\":%u,\"probes\":%u,\"channel\":%u,\"seconds_left\":%ld,\"message\":\"%s\","
        "\"script_running\":%s,\"script\":\"%s\",\"ble\":",
        mounted ? "true" : "false", (unsigned)used, (unsigned)total, survey ? "true" : "false",
        capture_kind, capture_name, (unsigned)saved, (unsigned)dropped, (unsigned)capture_bytes,
        (unsigned)deauth, (unsigned)disassoc, (unsigned)probes, channel,
        capture_kind ? (long)((capture_until - now_ms() + 999) / 1000) : 0,
        escaped, script_running ? "true" : "false", script);
    xSemaphoreGive(files_lock);
    if (n > 0 && n < 4400) {
        int count = ble_scan_json(json + n, 4608 - n - 1);
        if (count > 0 && n + count + 1 < 4608) {
            n += count;
            json[n++] = '}';
            json[n] = 0;
        } else n = -1;
    } else n = -1;
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t result = n > 0 && n < 4608 ? httpd_resp_send(req, json, n) : httpd_resp_send_500(req);
    free(json);
    return result;
}

static esp_err_t action_handler(httpd_req_t *req)
{
    char action[24], filter[20], duration[8];
    query(req, "action", action, sizeof(action));
    query(req, "bssid", filter, sizeof(filter));
    query(req, "seconds", duration, sizeof(duration));
    bool ok = cyber_command(action, filter, duration[0] ? atoi(duration) : 30);
    httpd_resp_set_type(req, "application/json");
    if (!ok) return reject(req, "409 Conflict", message);
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

bool cyber_command(const char *action, const char *filter, int seconds)
{
    if (!files_lock) return false;
    bool ok = false;
    if (!strcmp(action, "survey-on") && mounted) { survey = true; wifi_scan_start(); ok = true; }
    else if (!strcmp(action, "survey-off")) { survey = false; ok = true; }
    else if (!strcmp(action, "capture-wifi") || !strcmp(action, "capture-eth"))
        ok = begin_capture(!strcmp(action, "capture-wifi") ? CAP_WIFI : CAP_ETH, filter, seconds);
    else if (!strcmp(action, "capture-stop")) {
        xSemaphoreTake(files_lock, portMAX_DELAY);
        stop_capture_locked(); set_message("Capture saved."); xSemaphoreGive(files_lock);
        esp_wifi_set_promiscuous(false); monitoring = false; ok = true;
    } else if (!strcmp(action, "ble-scan")) {
        if (capture_kind || g.tool_running || g.wifi_speed.running || g.eth_speedtest.running)
            set_message("Stop captures and network tools before scanning Bluetooth.");
        else ok = ble_scan_start();
    }
    return ok;
}

bool cyber_summary(cyber_summary_t *out)
{
    if (!files_lock || xSemaphoreTake(files_lock, 0) != pdTRUE) return false;
    out->survey = survey;
    out->ble_busy = ble_scan_busy();
    out->capture = capture_kind;
    out->seconds = capture_kind ? (capture_until - now_ms() + 999) / 1000 : 0;
    out->saved = saved; out->dropped = dropped;
    snprintf(out->message, sizeof(out->message), "%s", message);
    xSemaphoreGive(files_lock);
    return true;
}

static esp_err_t files_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr_chunk(req, "[");
    DIR *dir = mounted ? opendir("/data") : NULL;
    struct dirent *entry;
    bool first = true;
    while (dir && (entry = readdir(dir))) {
        if (!valid_filename(entry->d_name)) continue;
        char path[80], row[180]; struct stat info;
        snprintf(path, sizeof(path), "/data/%s", entry->d_name);
        if (stat(path, &info)) continue;
        snprintf(row, sizeof(row), "%s{\"name\":\"%s\",\"size\":%ld,\"active\":%s}",
                 first ? "" : ",", entry->d_name, (long)info.st_size,
                 ((capture_kind && !strcmp(capture_name, entry->d_name)) ||
                  (survey && !strcmp(entry->d_name, "wifi-survey.csv"))) ? "true" : "false");
        if (httpd_resp_sendstr_chunk(req, row) != ESP_OK) break;
        first = false;
    }
    if (dir) closedir(dir);
    httpd_resp_sendstr_chunk(req, "]");
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t file_handler(httpd_req_t *req)
{
    char name[64], path[80];
    if (!mounted || !query(req, "name", name, sizeof(name)) || !valid_filename(name))
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid local file.");
    xSemaphoreTake(files_lock, portMAX_DELAY);
    if ((capture_kind && !strcmp(name, capture_name)) || (survey && !strcmp(name, "wifi-survey.csv"))) {
        xSemaphoreGive(files_lock);
        return reject(req, "409 Conflict", "Stop recording before opening or deleting this file.");
    }
    snprintf(path, sizeof(path), "/data/%s", name);
    if (req->method == HTTP_DELETE) {
        int result = unlink(path);
        xSemaphoreGive(files_lock);
        return result ? httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "File not found.") : httpd_resp_sendstr(req, "{\"ok\":true}");
    }
    FILE *file = fopen(path, "rb");
    xSemaphoreGive(files_lock);
    if (!file) return httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "File not found.");
    char disposition[96];
    snprintf(disposition, sizeof(disposition), "attachment; filename=\"%s\"", name);
    httpd_resp_set_type(req, strstr(name, ".pcap") ? "application/vnd.tcpdump.pcap" : "text/plain");
    httpd_resp_set_hdr(req, "Content-Disposition", disposition);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    uint8_t bytes[1024]; size_t read;
    esp_err_t result = ESP_OK;
    while ((read = fread(bytes, 1, sizeof(bytes), file))) {
        result = httpd_resp_send_chunk(req, (char *)bytes, read);
        if (result != ESP_OK) break;
    }
    fclose(file);
    if (result == ESP_OK) result = httpd_resp_send_chunk(req, NULL, 0);
    return result;
}

static bool valid_script(char *text)
{
    unsigned count = 0; char *save;
    for (char *line = strtok_r(text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        line[strcspn(line, "\r")] = 0;
        if (!*line || *line == '#') continue;
        char *space = strchr(line, ' ');
        if (!space || strlen(space + 1) < 1 || strlen(space + 1) > 63 || ++count > 6) return false;
        *space = 0;
        if (strcmp(line, "ping") && strcmp(line, "dns") && strcmp(line, "port") && strcmp(line, "trace")) return false;
        for (char *p = space + 1; *p; p++) if (isspace((unsigned char)*p)) return false;
    }
    return count > 0;
}

static void script_task(void *arg)
{
    (void)arg;
    char *save;
    unsigned step = 0;
    for (char *line = strtok_r(script_text, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        line[strcspn(line, "\r")] = 0;
        if (!*line || *line == '#') continue;
        char *space = strchr(line, ' '); *space++ = 0;
        snprintf(script_message, sizeof(script_message), "Step %u: %s %s", ++step, line, space);
        int64_t limit = now_ms() + 60000;
        bool started = false;
        while (now_ms() < limit && !(started = tool_try_start(line, space))) vTaskDelay(pdMS_TO_TICKS(200));
        while (started && g.tool_running && now_ms() < limit) vTaskDelay(pdMS_TO_TICKS(200));
        if (!started || g.tool_running) {
            snprintf(script_message, sizeof(script_message), "Step %u timed out; check the tool log.", step);
            script_running = false; vTaskDelete(NULL);
        }
    }
    snprintf(script_message, sizeof(script_message), "%u diagnostic steps finished. Results are in Tools.", step);
    script_running = false;
    vTaskDelete(NULL);
}

static esp_err_t script_handler(httpd_req_t *req)
{
    if (script_running || req->content_len <= 0 || req->content_len > 1024)
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Busy, empty, or sequence exceeds 1 KB.");
    char text[1025]; int count = 0;
    while (count < req->content_len) {
        int bytes = httpd_req_recv(req, text + count, req->content_len - count);
        if (bytes <= 0) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Incomplete sequence.");
        count += bytes;
    }
    text[count] = 0;
    if (memchr(text, 0, count))
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Use a plain text sequence.");
    char *validation = strdup(text);
    bool valid = validation && valid_script(validation);
    free(validation);
    if (!valid) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Use up to six lines: ping, dns, port or trace, then a host.");
    snprintf(script_text, sizeof(script_text), "%s", text);
    if (mounted) {
        xSemaphoreTake(files_lock, portMAX_DELAY);
        FILE *file = fopen("/data/last-sequence.ng", "w");
        if (file) { fwrite(text, 1, count, file); fclose(file); }
        xSemaphoreGive(files_lock);
    }
    script_running = true;
    if (xTaskCreate(script_task, "sequence", 4096, NULL, 2, NULL) != pdPASS) {
        script_running = false;
        return reject(req, "503 Service Unavailable", "Not enough free memory.");
    }
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

void cyber_start(void)
{
    files_lock = xSemaphoreCreateMutex();
    if (!files_lock) return;
    const esp_partition_t *partition = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "storage");
    uint8_t header[512];
    bool blank = partition != NULL;
    for (size_t offset = 0; blank && offset < partition->size; offset += sizeof(header)) {
        blank = esp_partition_read(partition, offset, header, sizeof(header)) == ESP_OK;
        for (unsigned i = 0; blank && i < sizeof(header); i++) blank = header[i] == 0xff;
        if (!(offset % 65536)) vTaskDelay(1);
    }
    esp_vfs_spiffs_conf_t cfg = {
        .base_path = "/data", .partition_label = "storage", .max_files = 6,
        .format_if_mount_failed = blank,
    };
    mounted = esp_vfs_spiffs_register(&cfg) == ESP_OK;
    if (!mounted) { set_message("Internal file storage did not mount."); return; }
    frames = xQueueCreate(4, sizeof(frame_t));
    if (!frames || xTaskCreate(writer_task, "capture_io", 6144, NULL, 1, NULL) != pdPASS) {
        if (frames) vQueueDelete(frames);
        frames = NULL; set_message("Capture recorder could not allocate memory.");
    }
    ESP_LOGI("cyber", "Internal storage ready; bounded packet recorder available");
}

void cyber_register(httpd_handle_t server)
{
    if (!files_lock) return;
    const httpd_uri_t routes[] = {
        {.uri="/api/cyber", .method=HTTP_GET, .handler=status_handler},
        {.uri="/api/cyber", .method=HTTP_POST, .handler=action_handler},
        {.uri="/api/files", .method=HTTP_GET, .handler=files_handler},
        {.uri="/api/file", .method=HTTP_GET, .handler=file_handler},
        {.uri="/api/file", .method=HTTP_DELETE, .handler=file_handler},
        {.uri="/api/sequence", .method=HTTP_POST, .handler=script_handler},
    };
    for (unsigned i = 0; i < sizeof(routes) / sizeof(routes[0]); i++)
        httpd_register_uri_handler(server, &routes[i]);
}
