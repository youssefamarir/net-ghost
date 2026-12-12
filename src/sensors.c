#include <math.h>
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "bme68x.h"
#include "board.h"
#include "buster.h"

static const char *TAG = "bme688";
static i2c_master_bus_handle_t sensor_bus;
static i2c_master_dev_handle_t sensor_device;
static struct bme68x_dev sensor;

static BME68X_INTF_RET_TYPE sensor_read(uint8_t reg, uint8_t *data, uint32_t length, void *context)
{
    return i2c_master_transmit_receive((i2c_master_dev_handle_t)context,
        &reg, 1, data, length, 100) == ESP_OK ? BME68X_OK : BME68X_E_COM_FAIL;
}

static BME68X_INTF_RET_TYPE sensor_write(uint8_t reg, const uint8_t *data, uint32_t length, void *context)
{
    uint8_t bytes[64];
    if (length > sizeof(bytes) - 1) return BME68X_E_INVALID_LENGTH;
    bytes[0] = reg;
    memcpy(bytes + 1, data, length);
    return i2c_master_transmit((i2c_master_dev_handle_t)context,
        bytes, length + 1, 100) == ESP_OK ? BME68X_OK : BME68X_E_COM_FAIL;
}

static void sensor_delay(uint32_t us, void *context)
{
    (void)context;
    if (us >= 2000) vTaskDelay(pdMS_TO_TICKS((us + 999) / 1000));
    else esp_rom_delay_us(us);
}

static void set_status(const char *status)
{
    bst_lock();
    snprintf(g.env.status, sizeof(g.env.status), "%s", status);
    bst_unlock();
}

static bool attach_sensor(i2c_master_bus_handle_t bus, int sda, int scl)
{
    const uint8_t addresses[] = { BME68X_I2C_ADDR_HIGH, BME68X_I2C_ADDR_LOW };
    for (size_t i = 0; i < sizeof(addresses); i++) {
        if (i2c_master_probe(bus, addresses[i], 40) != ESP_OK) continue;
        i2c_device_config_t cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = addresses[i],
            .scl_speed_hz = 100000,
        };
        if (i2c_master_bus_add_device(bus, &cfg, &sensor_device) != ESP_OK) continue;
        // Read identity before resetting a device that happens to share an address.
        uint8_t reg = BME68X_REG_CHIP_ID, chip = 0;
        if (i2c_master_transmit_receive(sensor_device, &reg, 1, &chip, 1, 100) != ESP_OK ||
            chip != BME68X_CHIP_ID) {
            i2c_master_bus_rm_device(sensor_device);
            sensor_device = NULL;
            continue;
        }
        memset(&sensor, 0, sizeof(sensor));
        sensor.intf = BME68X_I2C_INTF;
        sensor.read = sensor_read;
        sensor.write = sensor_write;
        sensor.delay_us = sensor_delay;
        sensor.intf_ptr = sensor_device;
        sensor.amb_temp = 25;
        if (bme68x_init(&sensor) == BME68X_OK) {
            bst_lock();
            g.env.present = true;
            g.env.address = addresses[i];
            g.env.sda = sda;
            g.env.scl = scl;
            bst_unlock();
            ESP_LOGI(TAG, "BME68x detected at 0x%02x, SDA GPIO%d / SCL GPIO%d, variant %u",
                     addresses[i], sda, scl, (unsigned)sensor.variant_id);
            return true;
        }
        i2c_master_bus_rm_device(sensor_device);
        sensor_device = NULL;
    }
    return false;
}

static bool find_sensor(void)
{
    if (sensor_bus && attach_sensor(sensor_bus, BME_SDA, BME_SCL)) return true;
    // The touch bus may also have the BME688 attached. Use its existing handle.
    i2c_master_bus_handle_t shared = NULL;
    return i2c_master_get_bus_handle(I2C_NUM_0, &shared) == ESP_OK &&
           attach_sensor(shared, TP_SDA, TP_SCL);
}

static void sensor_task(void *arg)
{
    (void)arg;
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_1,
        .sda_io_num = BME_SDA,
        .scl_io_num = BME_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    if (i2c_new_master_bus(&bus_cfg, &sensor_bus) != ESP_OK) {
        sensor_bus = NULL;
        ESP_LOGW(TAG, "Dedicated sensor bus unavailable, trying the existing touch bus");
    }
    struct bme68x_conf conf = {
        .os_hum = BME68X_OS_2X,
        .os_temp = BME68X_OS_4X,
        .os_pres = BME68X_OS_4X,
        .filter = BME68X_FILTER_SIZE_3,
        .odr = BME68X_ODR_NONE,
    };
    struct bme68x_heatr_conf heat = { .enable = BME68X_ENABLE, .heatr_temp = 320, .heatr_dur = 150 };
    bool configured = false;
    unsigned missed = 0;
    for (;;) {
        if (!configured) {
            set_status("Searching on GPIO1/2 and touch I2C");
            if (!find_sensor()) {
                set_status("No sensor found; check 3.3V, GND, SDA/SCL");
                ESP_LOGW(TAG, "No BME68x at 0x76/0x77 on GPIO%d/%d or GPIO%d/%d",
                         BME_SDA, BME_SCL, TP_SDA, TP_SCL);
                vTaskDelay(pdMS_TO_TICKS(5000));
                continue;
            }
            configured = bme68x_set_conf(&conf, &sensor) == BME68X_OK &&
                         bme68x_set_heatr_conf(BME68X_FORCED_MODE, &heat, &sensor) == BME68X_OK;
            if (!configured) set_status("Sensor configuration failed; retrying");
        }
        struct bme68x_data reading = {0};
        uint8_t count = 0;
        bool measured = configured && bme68x_set_op_mode(BME68X_FORCED_MODE, &sensor) == BME68X_OK;
        if (measured) {
            uint32_t us = bme68x_get_meas_dur(BME68X_FORCED_MODE, &conf, &sensor) + heat.heatr_dur * 1000U;
            sensor_delay(us, NULL);
            measured = bme68x_get_data(BME68X_FORCED_MODE, &reading, &count, &sensor) == BME68X_OK &&
                       count > 0 && (reading.status & BME68X_NEW_DATA_MSK) &&
                       isfinite(reading.temperature) && isfinite(reading.humidity) && isfinite(reading.pressure);
        }
        bst_lock();
        if (measured) {
            missed = 0;
            g.env.valid = true;
            g.env.temperature_c = reading.temperature;
            g.env.humidity_pct = reading.humidity;
            g.env.pressure_hpa = reading.pressure / 100.0f;
            g.env.gas_kohm = reading.gas_resistance / 1000.0f;
            g.env.gas_valid = (reading.status & (BME68X_GASM_VALID_MSK | BME68X_HEAT_STAB_MSK)) ==
                             (BME68X_GASM_VALID_MSK | BME68X_HEAT_STAB_MSK);
            g.env.samples++;
            g.env.last_ms = now_ms();
            snprintf(g.env.status, sizeof(g.env.status), "%s", g.env.gas_valid ? "Live" : "Live; gas heater warming");
            sensor.amb_temp = (int8_t)reading.temperature;
        } else {
            g.env.valid = false;
            g.env.gas_valid = false;
            g.env.errors++;
            snprintf(g.env.status, sizeof(g.env.status), "Read failed; retrying");
        }
        env_t snapshot = g.env;
        bst_unlock();
        if (measured) {
            ESP_LOGI(TAG, "sample %u: %.2f C, %.2f %%RH, %.2f hPa, gas %.2f kOhm (%s)",
                     (unsigned)snapshot.samples, snapshot.temperature_c, snapshot.humidity_pct,
                     snapshot.pressure_hpa, snapshot.gas_kohm, snapshot.gas_valid ? "valid" : "warming");
        } else if (++missed >= 3 || !configured) {
            configured = false;
            missed = 0;
            if (sensor_device) i2c_master_bus_rm_device(sensor_device);
            sensor_device = NULL;
            bst_lock();
            g.env.present = false;
            bst_unlock();
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}

void sensors_start(void)
{
    if (xTaskCreate(sensor_task, "bme688", 4096, NULL, 2, NULL) != pdPASS)
        set_status("Sensor task could not start");
}
