#include "tank_care.hpp"

#ifndef TANK_CARE_HOST
#include "aht20.hpp"
#include "mic.hpp"
#include "wifi_time.hpp"

#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <nvs.h>
#include <time.h>
#endif

namespace {

constexpr int kOxyStepSec = 180;
constexpr int kHungrySec = 40 * 60;
constexpr int kFishBase = 3;
constexpr int kFishMax = 5;
constexpr float kAirSec = 12.0f;
constexpr float kScareSec = 2.2f;
constexpr float kRefractSec = 2.5f;
constexpr float kBaseSec = 2.0f;
constexpr float kLoudSec = 1.5f;
constexpr float kSaveRetrySec = 5.0f;

int s_oxygen = 85;
float s_oxy_acc = 0;
float s_boot = 0;
float s_since_eat = 0;
bool s_have_eat = false;
long long s_fed_at = 0;
long long s_oxy_at = 0;
bool s_airing = false;
float s_air_left = 0;
int s_pellets = 4;
int s_sense = 1;
int s_fish_n = kFishBase;
bool s_ready_temp = false;
float s_temp = 0;
float s_humid = 0;
bool s_cold = false;
bool s_hot = false;
bool s_mic_live = false;
float s_base_sum = 0;
float s_base_t = 0;
float s_base = 0;
bool s_base_ready = false;
bool s_scared = false;
float s_scare_left = 0;
float s_refract = 0;
bool s_loud = false;
float s_loud_t = 0;
bool s_dirty = false;
long long s_save_retry_until_us = 0;
bool s_clock_applied = false;
bool s_ate_this_boot = false;
bool s_aired_this_boot = false;
int s_boot_oxygen = 85;
long long s_boot_oxy_at = 0;
long long s_boot_fed_at = 0;

#ifdef TANK_CARE_HOST
bool s_host_clock_valid = false;
long long s_host_now = 0;
#else
SemaphoreHandle_t s_mutex = nullptr;
#endif

bool MutexReady() {
#ifdef TANK_CARE_HOST
    return true;
#else
    return s_mutex != nullptr;
#endif
}

long long NowUs() {
#ifdef TANK_CARE_HOST
    return 0;
#else
    return static_cast<long long>(esp_timer_get_time());
#endif
}

struct Lock {
    bool held = false;
    Lock() {
#ifndef TANK_CARE_HOST
        if (s_mutex != nullptr &&
            xSemaphoreTakeRecursive(s_mutex, portMAX_DELAY) == pdTRUE) {
            held = true;
        }
#endif
    }
    ~Lock() {
#ifndef TANK_CARE_HOST
        if (held) {
            xSemaphoreGiveRecursive(s_mutex);
        }
#endif
    }
    bool ok() const {
#ifdef TANK_CARE_HOST
        return true;
#else
        return held;
#endif
    }
};

bool ClockValid() {
#ifdef TANK_CARE_HOST
    return s_host_clock_valid;
#else
    return time_valid();
#endif
}

long long ClockNow() {
#ifdef TANK_CARE_HOST
    return s_host_now;
#else
    return static_cast<long long>(time(nullptr));
#endif
}

int OxyStepSec() {
    if (s_fish_n <= 0) {
        return 0;
    }
    return kOxyStepSec * kFishBase / s_fish_n;
}

int HungrySec() {
    if (s_fish_n <= 0) {
        return 0;
    }
    return kHungrySec * kFishBase / s_fish_n;
}

bool HungryNow() {
    const int need = HungrySec();
    if (need <= 0) {
        return false;
    }
    if (s_have_eat) {
        return s_since_eat >= static_cast<float>(need);
    }
    return s_boot >= static_cast<float>(need);
}

int ScareDelta() {
    if (s_sense <= 0) {
        return 18;
    }
    if (s_sense >= 2) {
        return 8;
    }
    return 12;
}

void MarkDirty() { s_dirty = true; }

void NoteSaveFail() {
    s_dirty = true;
    s_save_retry_until_us = NowUs() + static_cast<long long>(kSaveRetrySec * 1000000.0f);
}

bool Save() {
    if (!MutexReady()) {
        return false;
    }
#ifdef TANK_CARE_HOST
    s_dirty = false;
    s_save_retry_until_us = 0;
    return true;
#else
    nvs_handle_t handle = 0;
    if (nvs_open("tank", NVS_READWRITE, &handle) != ESP_OK) {
        NoteSaveFail();
        return false;
    }
    const bool ok = nvs_set_u8(handle, "pellets", static_cast<uint8_t>(s_pellets)) == ESP_OK &&
                    nvs_set_u8(handle, "sense", static_cast<uint8_t>(s_sense)) == ESP_OK &&
                    nvs_set_u8(handle, "oxygen", static_cast<uint8_t>(s_oxygen)) == ESP_OK &&
                    nvs_set_i64(handle, "oxy_at", s_oxy_at) == ESP_OK &&
                    nvs_set_i64(handle, "fed_at", s_fed_at) == ESP_OK;
    bool committed = false;
    if (ok) {
        committed = nvs_commit(handle) == ESP_OK;
    }
    nvs_close(handle);
    if (committed) {
        s_dirty = false;
        s_save_retry_until_us = 0;
    } else {
        NoteSaveFail();
    }
    return committed;
#endif
}

void SnapshotBoot() {
    s_boot_oxygen = s_oxygen;
    s_boot_oxy_at = s_oxy_at;
    s_boot_fed_at = s_fed_at;
    s_clock_applied = false;
    s_ate_this_boot = false;
    s_aired_this_boot = false;
}

void ApplyWallClock() {
    if (s_clock_applied || !ClockValid()) {
        return;
    }
    const long long now = ClockNow();
    if (s_airing || s_aired_this_boot) {
        if (!s_airing) {
            s_oxy_at = now - static_cast<long long>(s_oxy_acc);
        }
    } else if (s_boot_oxy_at > 0 && now > s_boot_oxy_at) {
        const int step = OxyStepSec();
        if (step > 0) {
            const int steps = static_cast<int>((now - s_boot_oxy_at) / step);
            s_oxygen = s_boot_oxygen - steps;
            if (s_oxygen < 0) {
                s_oxygen = 0;
            }
            s_oxy_at = s_boot_oxy_at + static_cast<long long>(steps) * step;
            s_oxy_acc = static_cast<float>(now - s_oxy_at);
        } else {
            s_oxy_at = now;
            s_oxy_acc = 0;
        }
    } else if (s_boot_oxy_at <= 0) {
        s_oxy_at = now;
    }
    if (s_ate_this_boot) {
        s_fed_at = now - static_cast<long long>(s_since_eat);
    } else if (s_boot_fed_at > 0 && now >= s_boot_fed_at) {
        s_have_eat = true;
        s_fed_at = s_boot_fed_at;
        s_since_eat = static_cast<float>(now - s_boot_fed_at);
    }
    s_clock_applied = true;
    MarkDirty();
}

void StampOxygenTime() {
    if (ClockValid()) {
        s_oxy_at = ClockNow();
    } else if (s_oxy_at > 0) {
        const int step = OxyStepSec();
        if (step > 0) {
            s_oxy_at += step;
        }
    }
}

void ResetState() {
    s_oxygen = 85;
    s_oxy_acc = 0;
    s_boot = 0;
    s_since_eat = 0;
    s_have_eat = false;
    s_fed_at = 0;
    s_oxy_at = 0;
    s_airing = false;
    s_air_left = 0;
    s_pellets = 4;
    s_sense = 1;
    s_fish_n = kFishBase;
    s_ready_temp = false;
    s_temp = 0;
    s_humid = 0;
    s_cold = false;
    s_hot = false;
    s_mic_live = false;
    s_base_sum = 0;
    s_base_t = 0;
    s_base = 0;
    s_base_ready = false;
    s_scared = false;
    s_scare_left = 0;
    s_refract = 0;
    s_loud = false;
    s_loud_t = 0;
    s_dirty = false;
    s_save_retry_until_us = 0;
    s_clock_applied = false;
    s_ate_this_boot = false;
    s_aired_this_boot = false;
    s_boot_oxygen = 85;
    s_boot_oxy_at = 0;
    s_boot_fed_at = 0;
#ifdef TANK_CARE_HOST
    s_host_clock_valid = false;
    s_host_now = 0;
#endif
}

void Tick(float dt) {
    if (dt < 0) {
        dt = 0;
    }
    s_boot += dt;
    if (s_have_eat) {
        s_since_eat += dt;
    }
    if (s_airing) {
        s_air_left -= dt;
        if (s_air_left <= 0) {
            s_airing = false;
            s_air_left = 0;
            s_oxygen = 100;
            s_oxy_acc = 0;
            s_aired_this_boot = true;
            if (ClockValid()) {
                s_oxy_at = ClockNow();
            }
            MarkDirty();
        }
    } else {
        const int step = OxyStepSec();
        if (step > 0) {
            s_oxy_acc += dt;
            while (s_oxy_acc >= static_cast<float>(step)) {
                s_oxy_acc -= static_cast<float>(step);
                if (s_oxygen > 0) {
                    s_oxygen -= 1;
                }
                StampOxygenTime();
                MarkDirty();
            }
        }
    }
    if (s_scared) {
        s_scare_left -= dt;
        if (s_scare_left <= 0) {
            s_scared = false;
            s_scare_left = 0;
            s_refract = kRefractSec;
        }
    } else if (s_refract > 0) {
        s_refract -= dt;
        if (s_refract < 0) {
            s_refract = 0;
        }
    }
}

void ApplyClimate(bool ready, float temp_c, float humid) {
    s_ready_temp = ready;
    s_temp = temp_c;
    s_humid = humid;
    if (!ready) {
        s_cold = false;
        s_hot = false;
        return;
    }
    if (s_cold) {
        if (temp_c >= 21.0f) {
            s_cold = false;
        }
    } else if (temp_c <= 20.0f) {
        s_cold = true;
    }
    if (s_hot) {
        if (temp_c <= 27.0f) {
            s_hot = false;
        }
    } else if (temp_c >= 28.0f) {
        s_hot = true;
    }
    if (s_cold) {
        s_hot = false;
    }
}

void ApplyHear(bool live, bool ready, float db, float dt) {
    if (dt < 0) {
        dt = 0;
    }
    s_mic_live = live && ready;
    if (!s_mic_live) {
        s_loud = false;
        s_loud_t = 0;
        s_base_ready = false;
        s_base_sum = 0;
        s_base_t = 0;
        s_scared = false;
        s_scare_left = 0;
        s_refract = 0;
        return;
    }
    if (!s_base_ready) {
        s_base_sum += db * dt;
        s_base_t += dt;
        if (s_base_t >= kBaseSec && s_base_t > 0) {
            s_base = s_base_sum / s_base_t;
            s_base_ready = true;
        }
        return;
    }
    const float scare_at = s_base + static_cast<float>(ScareDelta());
    const float loud_at = s_base + static_cast<float>(ScareDelta() - 4);
    if (!s_scared && s_refract <= 0 && db > scare_at) {
        s_scared = true;
        s_scare_left = kScareSec;
    }
    if (db > loud_at) {
        s_loud_t += dt;
        if (s_loud_t >= kLoudSec) {
            s_loud = true;
        }
    } else {
        s_loud_t = 0;
        s_loud = false;
    }
}

}  // namespace

void tank_care_init() {
#ifndef TANK_CARE_HOST
    if (s_mutex == nullptr) {
        s_mutex = xSemaphoreCreateRecursiveMutex();
    }
#endif
    Lock lock;
    if (!lock.ok()) {
        return;
    }
    ResetState();
#ifndef TANK_CARE_HOST
    nvs_handle_t handle = 0;
    uint8_t pellets = 4;
    uint8_t sense = 1;
    uint8_t oxygen = 85;
    uint8_t fish_n = kFishBase;
    int64_t oxy_at = 0;
    int64_t fed_at = 0;
    if (nvs_open("tank", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "pellets", &pellets);
        nvs_get_u8(handle, "sense", &sense);
        nvs_get_u8(handle, "oxygen", &oxygen);
        nvs_get_u8(handle, "fish_n", &fish_n);
        nvs_get_i64(handle, "oxy_at", &oxy_at);
        nvs_get_i64(handle, "fed_at", &fed_at);
        nvs_close(handle);
    }
    if (pellets == 2 || pellets == 4 || pellets == 6) {
        s_pellets = pellets;
    }
    if (sense <= 2) {
        s_sense = sense;
    }
    if (oxygen <= 100) {
        s_oxygen = oxygen;
    }
    if (fish_n <= kFishMax) {
        s_fish_n = fish_n;
    }
    s_oxy_at = oxy_at;
    s_fed_at = fed_at;
#endif
    SnapshotBoot();
    ApplyWallClock();
}

void tank_care_poll(float dt_sec) {
    Lock lock;
    if (!lock.ok()) {
        return;
    }
    Tick(dt_sec);
    ApplyWallClock();
#ifndef TANK_CARE_HOST
    ApplyClimate(aht20_ready(), aht20_temp_c(), aht20_humidity());
    ApplyHear(mic_live(), mic_noise_ready(), mic_noise_db(), dt_sec);
#endif
}

void tank_care_flush() {
    Lock lock;
    if (!lock.ok() || !s_dirty) {
        return;
    }
    if (NowUs() < s_save_retry_until_us) {
        return;
    }
    Save();
}

void tank_care_set_fish(int n) {
    Lock lock;
    if (!lock.ok()) {
        return;
    }
    if (n < 0) {
        n = 0;
    }
    if (n > kFishMax) {
        n = kFishMax;
    }
    if (n == s_fish_n) {
        return;
    }
    const int old_step = OxyStepSec();
    s_fish_n = n;
    const int new_step = OxyStepSec();
    if (old_step > 0 && new_step > 0) {
        s_oxy_acc = s_oxy_acc * static_cast<float>(new_step) / static_cast<float>(old_step);
    } else {
        s_oxy_acc = 0;
    }
}

void tank_care_note_eaten() {
    Lock lock;
    if (!lock.ok()) {
        return;
    }
    s_have_eat = true;
    s_since_eat = 0;
    s_ate_this_boot = true;
    if (ClockValid()) {
        s_fed_at = ClockNow();
        Save();
    }
}

void tank_care_start_air() {
    Lock lock;
    if (!lock.ok()) {
        return;
    }
    s_airing = true;
    s_air_left = kAirSec;
}

bool tank_care_set(int pellets, int sense) {
    Lock lock;
    if (!lock.ok()) {
        return false;
    }
    if (!(pellets == 2 || pellets == 4 || pellets == 6) || sense < 0 || sense > 2) {
        return false;
    }
    s_pellets = pellets;
    s_sense = sense;
    Save();
    return true;
}

int tank_care_pellets() {
    Lock lock;
    if (!lock.ok()) {
        return 4;
    }
    return s_pellets;
}
int tank_care_sense() {
    Lock lock;
    if (!lock.ok()) {
        return 1;
    }
    return s_sense;
}

const char* tank_care_sense_name() {
    Lock lock;
    if (!lock.ok()) {
        return "mid";
    }
    if (s_sense <= 0) {
        return "low";
    }
    if (s_sense >= 2) {
        return "high";
    }
    return "mid";
}

int tank_care_oxygen() {
    Lock lock;
    if (!lock.ok()) {
        return 85;
    }
    return s_oxygen;
}
bool tank_care_airing() {
    Lock lock;
    if (!lock.ok()) {
        return false;
    }
    return s_airing;
}

bool tank_care_hungry() {
    Lock lock;
    if (!lock.ok()) {
        return false;
    }
    return HungryNow();
}

bool tank_care_low_air() {
    Lock lock;
    if (!lock.ok()) {
        return false;
    }
    return s_oxygen < 40;
}
bool tank_care_scared() {
    Lock lock;
    if (!lock.ok()) {
        return false;
    }
    return s_scared;
}
bool tank_care_loud() {
    Lock lock;
    if (!lock.ok()) {
        return false;
    }
    return s_loud;
}

const char* tank_care_health() {
    Lock lock;
    if (!lock.ok()) {
        return "calm";
    }
    if (s_scared) {
        return "scare";
    }
    if (s_oxygen < 40) {
        return "lowair";
    }
    if (HungryNow()) {
        return "hungry";
    }
    if (s_cold) {
        return "cold";
    }
    if (s_hot) {
        return "hot";
    }
    return "calm";
}

const char* tank_care_climate() {
    Lock lock;
    if (!lock.ok() || !s_ready_temp) {
        return "none";
    }
    if (s_cold) {
        return "cold";
    }
    if (s_hot) {
        return "hot";
    }
    return "ok";
}

const char* tank_care_hear() {
    Lock lock;
    if (!lock.ok() || !s_mic_live) {
        return "none";
    }
    if (s_scared) {
        return "scare";
    }
    if (s_loud) {
        return "loud";
    }
    return "quiet";
}

int tank_care_fed_min() {
    Lock lock;
    if (!lock.ok()) {
        return 0;
    }
    const float sec = s_have_eat ? s_since_eat : s_boot;
    return static_cast<int>(sec / 60.0f);
}

int tank_care_temp_tenths() {
    Lock lock;
    if (!lock.ok()) {
        return 0;
    }
    return static_cast<int>(s_temp * 10.0f + (s_temp >= 0 ? 0.5f : -0.5f));
}
int tank_care_humid() {
    Lock lock;
    if (!lock.ok()) {
        return 0;
    }
    return static_cast<int>(s_humid + 0.5f);
}
bool tank_care_climate_ready() {
    Lock lock;
    if (!lock.ok()) {
        return false;
    }
    return s_ready_temp;
}

float tank_care_speed_scale() {
    Lock lock;
    if (!lock.ok()) {
        return 1.0f;
    }
    if (s_scared) {
        return 1.8f;
    }
    float scale = 1.0f;
    if (s_cold) {
        scale *= 0.7f;
    } else if (s_hot) {
        scale *= 1.25f;
    }
    const bool hungry = HungryNow();
    if (hungry) {
        scale *= 0.8f;
    }
    if (s_oxygen < 40) {
        scale *= 0.75f;
    }
    if (s_loud) {
        scale *= 0.75f;
    }
    if (s_airing) {
        scale *= 1.35f;
    }
    if (scale < 0.55f) {
        scale = 0.55f;
    }
    if (scale > 1.8f) {
        scale = 1.8f;
    }
    return scale;
}

void tank_care_reset_for_test() {
    Lock lock;
    if (!lock.ok()) {
        return;
    }
    ResetState();
}

void tank_care_advance_for_test(int seconds) {
    Lock lock;
    if (!lock.ok() || seconds < 0) {
        return;
    }
    Tick(static_cast<float>(seconds));
}

void tank_care_set_climate_for_test(bool ready, float temp_c, float humid) {
    Lock lock;
    if (!lock.ok()) {
        return;
    }
    ApplyClimate(ready, temp_c, humid);
}

void tank_care_note_noise_for_test(bool live, bool ready, float db, float dt_sec) {
    Lock lock;
    if (!lock.ok()) {
        return;
    }
    ApplyHear(live, ready, db, dt_sec);
}

void tank_care_restore_for_test(int oxygen, long long oxy_at, long long fed_at) {
    Lock lock;
    if (!lock.ok()) {
        return;
    }
    ResetState();
    if (oxygen < 0) {
        oxygen = 0;
    }
    if (oxygen > 100) {
        oxygen = 100;
    }
    s_oxygen = oxygen;
    s_oxy_at = oxy_at;
    s_fed_at = fed_at;
    SnapshotBoot();
}

void tank_care_set_clock_for_test(bool valid, long long now) {
    Lock lock;
    if (!lock.ok()) {
        return;
    }
#ifdef TANK_CARE_HOST
    s_host_clock_valid = valid;
    s_host_now = now;
#else
    (void)valid;
    (void)now;
#endif
}

long long tank_care_fed_at_for_test() {
    Lock lock;
    if (!lock.ok()) {
        return 0;
    }
    return s_fed_at;
}
