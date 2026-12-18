#include "aht20.hpp"

#include "board_config.h"

#include <esp_log.h>
#include <esp_timer.h>

#include <driver/i2c_master.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {

constexpr const char* kTag = "aht20";
constexpr uint8_t kAddr = 0x38;

constexpr int kBatch = 5;
i2c_master_dev_handle_t s_dev = nullptr;
bool s_ok = false;
bool s_waiting = false;
int64_t s_ready_at = 0;
int64_t s_next_measure = 0;
float s_temp = 0;
float s_rh = 0;
float s_temps[kBatch];
float s_humis[kBatch];
int s_got = 0;

bool WriteCmd(const uint8_t* data, size_t n) {
    if (s_dev == nullptr) {
        return false;
    }
    return i2c_master_transmit(s_dev, data, n, 50) == ESP_OK;
}

bool ReadStatus(uint8_t* status) {
    const uint8_t cmd = 0x71;
    return s_dev != nullptr &&
           i2c_master_transmit_receive(s_dev, &cmd, 1, status, 1, 50) == ESP_OK;
}

void Sort(float* v, int n) {
    for (int i = 0; i < n - 1; ++i) {
        for (int j = i + 1; j < n; ++j) {
            if (v[i] > v[j]) {
                const float t = v[i];
                v[i] = v[j];
                v[j] = t;
            }
        }
    }
}

void PublishBatch() {
    float temps[kBatch];
    float humis[kBatch];
    for (int i = 0; i < s_got; ++i) {
        temps[i] = s_temps[i];
        humis[i] = s_humis[i];
    }
    Sort(temps, s_got);
    Sort(humis, s_got);
    const float mid_t = temps[s_got / 2];
    const float mid_h = humis[s_got / 2];
    float temp_sum = 0;
    float humi_sum = 0;
    int kept = 0;
    for (int i = 0; i < s_got; ++i) {
        if (temps[i] - mid_t <= 10.0f && mid_t - temps[i] <= 10.0f && humis[i] - mid_h <= 20.0f &&
            mid_h - humis[i] <= 20.0f) {
            temp_sum += temps[i];
            humi_sum += humis[i];
            ++kept;
        }
    }
    s_got = 0;
    if (kept < 2) {
        return;
    }
    s_temp = temp_sum / static_cast<float>(kept);
    s_rh = humi_sum / static_cast<float>(kept);
    s_ok = true;
    ESP_LOGI(kTag, "temp=%.2f humi=%.2f (%d)", s_temp, s_rh, kept);
}

}  // namespace

void aht20_init() {
    i2c_master_bus_config_t bus = {};
    bus.i2c_port = I2C_NUM_0;
    bus.sda_io_num = static_cast<gpio_num_t>(BOARD_I2C_SDA);
    bus.scl_io_num = static_cast<gpio_num_t>(BOARD_I2C_SCL);
    bus.clk_source = I2C_CLK_SRC_DEFAULT;
    bus.glitch_ignore_cnt = 7;
    bus.flags.enable_internal_pullup = 1;

    i2c_master_bus_handle_t bus_handle = nullptr;
    esp_err_t err = i2c_new_master_bus(&bus, &bus_handle);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "i2c bus: %s", esp_err_to_name(err));
        return;
    }

    i2c_device_config_t dev = {};
    dev.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev.device_address = kAddr;
    dev.scl_speed_hz = BOARD_I2C_HZ;
    err = i2c_master_bus_add_device(bus_handle, &dev, &s_dev);
    if (err != ESP_OK) {
        ESP_LOGW(kTag, "aht20 add: %s", esp_err_to_name(err));
        return;
    }

    vTaskDelay(pdMS_TO_TICKS(40));
    uint8_t status = 0;
    if (!ReadStatus(&status)) {
        ESP_LOGW(kTag, "AHT20 没有应答，温湿度会显示 --");
        s_dev = nullptr;
        return;
    }
    if ((status & 0x08) == 0) {
        const uint8_t init_cmd[] = {0xBE, 0x08, 0x00};
        if (!WriteCmd(init_cmd, sizeof(init_cmd))) {
            ESP_LOGW(kTag, "AHT20 校准命令没有应答");
            s_dev = nullptr;
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    ESP_LOGI(kTag, "AHT20 on SDA %d SCL %d", BOARD_I2C_SDA, BOARD_I2C_SCL);
    s_next_measure = esp_timer_get_time();
}

void aht20_poll() {
    if (s_dev == nullptr) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    if (!s_waiting) {
        if (now < s_next_measure) {
            return;
        }
        const uint8_t cmd[] = {0xAC, 0x33, 0x00};
        if (!WriteCmd(cmd, sizeof(cmd))) {
            s_next_measure = now + 1000000;
            return;
        }
        s_waiting = true;
        s_ready_at = now + 80000;
        return;
    }
    if (now < s_ready_at) {
        return;
    }
    const uint8_t status_cmd = 0x71;
    uint8_t data[6] = {};
    if (i2c_master_transmit_receive(s_dev, &status_cmd, 1, data, sizeof(data), 50) != ESP_OK ||
        (data[0] & 0x80) != 0) {
        s_waiting = false;
        s_next_measure = now + 50000;
        return;
    }
    const uint32_t raw_h = (static_cast<uint32_t>(data[1]) << 12) | (static_cast<uint32_t>(data[2]) << 4) |
                           (data[3] >> 4);
    const uint32_t raw_t = ((static_cast<uint32_t>(data[3]) & 0x0F) << 16) |
                           (static_cast<uint32_t>(data[4]) << 8) | data[5];
    const float rh = static_cast<float>(raw_h) * 100.0f / 1048576.0f;
    const float temp = static_cast<float>(raw_t) * 200.0f / 1048576.0f - 50.0f;
    s_waiting = false;
    if (temp < -40.0f || temp > 85.0f || rh < 0.0f || rh > 100.0f) {
        s_next_measure = now + 50000;
        return;
    }
    s_temps[s_got] = temp;
    s_humis[s_got] = rh;
    ++s_got;
    if (s_got >= kBatch) {
        PublishBatch();
        s_next_measure = now + 200000;
        return;
    }
    s_next_measure = now + 30000;
}

bool aht20_ready() { return s_ok; }
float aht20_temp_c() { return s_temp; }
float aht20_humidity() { return s_rh; }
