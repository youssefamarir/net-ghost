#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "board.h"

// The earlier TempSensor screen occupies GPIO33-37, so this build keeps PSRAM off.
static const board_wiring_t modern = {38, 40, 42, 41, 18, 15, 17, 16, 43, 44};
static const board_wiring_t legacy = {36, 35, 34, 33, 37, 21, 47, 48, 38, 39};
board_wiring_t board_wiring = {38, 40, 42, 41, 18, 15, 17, 16, 43, 44};

static bool touch_present(const board_wiring_t *wiring)
{
    gpio_config_t reset = {
        .pin_bit_mask = 1ULL << wiring->tp_rst,
        .mode = GPIO_MODE_OUTPUT,
    };
    if (gpio_config(&reset) != ESP_OK) return false;
    gpio_set_level(wiring->tp_rst, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(wiring->tp_rst, 1);
    vTaskDelay(pdMS_TO_TICKS(150));
    i2c_master_bus_config_t cfg = {
        .i2c_port = I2C_NUM_0, .sda_io_num = wiring->tp_sda,
        .scl_io_num = wiring->tp_scl, .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t bus = NULL;
    if (i2c_new_master_bus(&cfg, &bus) != ESP_OK) return false;
    bool found = i2c_master_probe(bus, TP_ADDR, 100) == ESP_OK;
    i2c_del_master_bus(bus);
    return found;
}

void board_detect(void)
{
    if (touch_present(&modern)) {
        board_wiring = modern;
        ESP_LOGI("board", "Round display: current NetGhost wiring, touch SDA17/SCL16");
    } else if (touch_present(&legacy)) {
        board_wiring = legacy;
        ESP_LOGI("board", "Round display: original TempSensor wiring, touch SDA47/SCL48");
    } else {
        ESP_LOGW("board", "Touch not detected on either known layout; using current NetGhost wiring");
    }
}
