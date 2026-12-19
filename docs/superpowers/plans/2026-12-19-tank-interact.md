# 鱼缸互动 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 鱼缸增加增氧、饥饿、缺氧、温度和声音反应，网页显示这一缸的健康和原因。

**Architecture:** 健康、氧气、饥饿、温度和声音判断放进 `tank_care`。`tank.cpp` 只根据这些状态改游速、目标和气泡。`pet_http.cpp` 提供状态和按钮。主循环只在鱼缸场景打开麦克风。

**Tech Stack:** ESP-IDF 5.5，现有 AHT20、INMP441、NVS、设备网页。主机上用 `c++` 跑 `tools/test_tank_care.cpp`。

**Spec:** `docs/superpowers/specs/2026-12-19-tank-interact-design.md`（已确认）

---

## 文件

- 新建 `main/tank_care.hpp`、`main/tank_care.cpp`：健康规则、NVS、氧气和饥饿计时。
- 新建 `tools/test_tank_care.cpp`：主机测试。
- 修改 `main/CMakeLists.txt`：加入 `tank_care.cpp`。
- 修改 `main/tank.cpp`、`main/tank.hpp`：游速、目标、气泡、吃到饲料、增氧请求。
- 修改 `main/main.cpp`：鱼缸场景采集麦克风。
- 修改 `main/pet_http.cpp`：`/status`、`/air`、`/tank` 和鱼缸页。

当前已注册 15 个 URI，上限 18。新增 `/air` 和 `/tank` 后是 17，不用改上限。

气泡放大用现成的 `blit_tilt(sprite, dx, dy, 0, 2)`。`blit_tilt` 的 `dx,dy` 是放大后图像的左上角。

时间用 `time_valid()` 和 `time(nullptr)`。

`POST /tank` 的 `sense` 用整数 `0`、`1`、`2`，分别表示低、中、高。`/status` 的 `sense` 用字符串 `low`、`mid`、`high`。

用户没有要求提交时，跳过各任务里的 commit 步骤。

### Task 1: 健康规则

**Files:**
- Create: `main/tank_care.hpp`
- Create: `main/tank_care.cpp`
- Create: `tools/test_tank_care.cpp`
- Modify: `main/CMakeLists.txt`

- [ ] **Step 1: 写失败测试**

写入 `tools/test_tank_care.cpp`：

```cpp
#include "tank_care.hpp"

#include <cstdio>
#include <cstring>

static int g_fails = 0;

static void Expect(bool ok, const char* name) {
    if (!ok) {
        std::printf("FAIL %s\n", name);
        ++g_fails;
    }
}

int main() {
    tank_care_reset_for_test();
    Expect(std::strcmp(tank_care_health(), "calm") == 0, "default calm");
    Expect(tank_care_oxygen() == 85, "default oxygen");
    Expect(std::strcmp(tank_care_hear(), "none") == 0, "default hear none");

    tank_care_reset_for_test();
    for (int i = 0; i < 46; ++i) {
        tank_care_advance_for_test(180);
    }
    Expect(tank_care_oxygen() == 39, "oxygen drops to 39");
    Expect(tank_care_low_air(), "low air flag");
    Expect(std::strcmp(tank_care_health(), "lowair") == 0, "low air health");

    tank_care_reset_for_test();
    tank_care_advance_for_test(40 * 60);
    Expect(tank_care_hungry(), "hungry after 40 min");
    Expect(tank_care_fed_min() == 40, "fed min from boot");
    Expect(std::strcmp(tank_care_health(), "hungry") == 0, "hungry health");
    tank_care_note_eaten();
    Expect(!tank_care_hungry(), "eat clears hunger");
    Expect(tank_care_fed_min() == 0, "fed min resets");

    tank_care_reset_for_test();
    tank_care_set_climate_for_test(true, 19.0f, 50.0f);
    Expect(std::strcmp(tank_care_climate(), "cold") == 0, "cold");
    tank_care_set_climate_for_test(true, 20.5f, 50.0f);
    Expect(std::strcmp(tank_care_climate(), "cold") == 0, "cold holds until 21");
    tank_care_set_climate_for_test(true, 21.0f, 50.0f);
    Expect(std::strcmp(tank_care_climate(), "ok") == 0, "cold clears");
    tank_care_set_climate_for_test(true, 28.0f, 50.0f);
    Expect(std::strcmp(tank_care_climate(), "hot") == 0, "hot");
    tank_care_set_climate_for_test(true, 27.5f, 50.0f);
    Expect(std::strcmp(tank_care_climate(), "hot") == 0, "hot holds until 27");
    tank_care_set_climate_for_test(true, 27.0f, 50.0f);
    Expect(std::strcmp(tank_care_climate(), "ok") == 0, "hot clears");
    tank_care_set_climate_for_test(false, 19.0f, 50.0f);
    Expect(std::strcmp(tank_care_climate(), "none") == 0, "sensor missing");

    tank_care_reset_for_test();
    tank_care_advance_for_test(40 * 60);
    tank_care_set_climate_for_test(true, 19.0f, 50.0f);
    for (int i = 0; i < 46; ++i) {
        tank_care_advance_for_test(180);
    }
    Expect(std::strcmp(tank_care_health(), "lowair") == 0, "low air beats hungry and cold");

    tank_care_reset_for_test();
    tank_care_start_air();
    Expect(tank_care_airing(), "air starts");
    tank_care_advance_for_test(12);
    Expect(!tank_care_airing(), "air ends");
    Expect(tank_care_oxygen() == 100, "air restores oxygen");

    tank_care_reset_for_test();
    Expect(tank_care_set(4, 1), "default settings accepted");
    Expect(!tank_care_set(3, 1), "bad pellet count rejected");
    Expect(tank_care_pellets() == 4, "bad set keeps pellets");
    Expect(!tank_care_set(4, 9), "bad sense rejected");
    Expect(tank_care_sense() == 1, "bad set keeps sense");
    Expect(tank_care_set(6, 2), "valid settings accepted");
    Expect(tank_care_pellets() == 6, "pellets stored");
    Expect(std::strcmp(tank_care_sense_name(), "high") == 0, "sense name");

    tank_care_reset_for_test();
    tank_care_note_noise_for_test(true, true, 40.0f, 2.0f);
    Expect(std::strcmp(tank_care_hear(), "quiet") == 0, "baseline quiet");
    tank_care_note_noise_for_test(true, true, 53.0f, 0.05f);
    Expect(tank_care_scared(), "mid scare at +13");
    Expect(std::strcmp(tank_care_health(), "scare") == 0, "scare health");
    tank_care_advance_for_test(2);
    Expect(!tank_care_scared(), "scare ends");

    tank_care_reset_for_test();
    tank_care_note_noise_for_test(false, false, 80.0f, 2.0f);
    Expect(!tank_care_scared(), "no mic no scare");
    Expect(std::strcmp(tank_care_hear(), "none") == 0, "no mic hear");

    tank_care_reset_for_test();
    tank_care_set_climate_for_test(true, 19.0f, 40.0f);
    tank_care_advance_for_test(40 * 60);
    for (int i = 0; i < 46; ++i) {
        tank_care_advance_for_test(180);
    }
    const float scale = tank_care_speed_scale();
    Expect(scale >= 0.55f && scale <= 1.8f, "speed clamp");

    if (g_fails != 0) {
        return 1;
    }
    std::printf("PASS\n");
    return 0;
}
```

- [ ] **Step 2: 运行测试，确认失败**

Run: `c++ -std=c++17 -DTANK_CARE_HOST -Imain tools/test_tank_care.cpp main/tank_care.cpp -o /tmp/test_tank_care`

Expected: 编译失败，找不到 `tank_care.hpp`。

- [ ] **Step 3: 写头文件和实现**

写入 `main/tank_care.hpp`：

```cpp
#pragma once

void tank_care_init();
void tank_care_poll(float dt_sec);
void tank_care_note_eaten();
void tank_care_start_air();
bool tank_care_set(int pellets, int sense);
int tank_care_pellets();
int tank_care_sense();
const char* tank_care_sense_name();
int tank_care_oxygen();
bool tank_care_airing();
bool tank_care_hungry();
bool tank_care_low_air();
bool tank_care_scared();
bool tank_care_loud();
const char* tank_care_health();
const char* tank_care_climate();
const char* tank_care_hear();
int tank_care_fed_min();
int tank_care_temp_tenths();
int tank_care_humid();
bool tank_care_climate_ready();
float tank_care_speed_scale();
void tank_care_reset_for_test();
void tank_care_advance_for_test(int seconds);
void tank_care_set_climate_for_test(bool ready, float temp_c, float humid);
void tank_care_note_noise_for_test(bool live, bool ready, float db, float dt_sec);
```

写入 `main/tank_care.cpp`：

```cpp
#include "tank_care.hpp"

#ifndef TANK_CARE_HOST
#include "aht20.hpp"
#include "mic.hpp"
#include "wifi_time.hpp"

#include <nvs.h>
#include <time.h>
#endif

namespace {

constexpr int kOxyStepSec = 180;
constexpr int kHungrySec = 40 * 60;
constexpr float kAirSec = 12.0f;
constexpr float kScareSec = 1.6f;
constexpr float kRefractSec = 2.5f;
constexpr float kBaseSec = 2.0f;
constexpr float kLoudSec = 1.5f;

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

int ScareDelta() {
    if (s_sense <= 0) {
        return 18;
    }
    if (s_sense >= 2) {
        return 8;
    }
    return 12;
}

void Save() {
#ifndef TANK_CARE_HOST
    nvs_handle_t handle = 0;
    if (nvs_open("tank", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u8(handle, "pellets", static_cast<uint8_t>(s_pellets));
    nvs_set_u8(handle, "sense", static_cast<uint8_t>(s_sense));
    nvs_set_u8(handle, "oxygen", static_cast<uint8_t>(s_oxygen));
    nvs_set_i64(handle, "oxy_at", s_oxy_at);
    nvs_set_i64(handle, "fed_at", s_fed_at);
    nvs_commit(handle);
    nvs_close(handle);
#endif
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
#ifndef TANK_CARE_HOST
            if (time_valid()) {
                s_oxy_at = static_cast<long long>(time(nullptr));
            }
#endif
            Save();
        }
    } else {
        s_oxy_acc += dt;
        while (s_oxy_acc >= static_cast<float>(kOxyStepSec)) {
            s_oxy_acc -= static_cast<float>(kOxyStepSec);
            if (s_oxygen > 0) {
                s_oxygen -= 1;
            }
#ifndef TANK_CARE_HOST
            if (time_valid()) {
                s_oxy_at = static_cast<long long>(time(nullptr));
            }
#endif
            Save();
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
    s_mic_live = live && ready;
    if (!s_mic_live) {
        s_loud = false;
        s_loud_t = 0;
        s_base_ready = false;
        s_base_sum = 0;
        s_base_t = 0;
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
    ResetState();
#ifndef TANK_CARE_HOST
    nvs_handle_t handle = 0;
    uint8_t pellets = 4;
    uint8_t sense = 1;
    uint8_t oxygen = 85;
    int64_t oxy_at = 0;
    int64_t fed_at = 0;
    if (nvs_open("tank", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "pellets", &pellets);
        nvs_get_u8(handle, "sense", &sense);
        nvs_get_u8(handle, "oxygen", &oxygen);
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
    s_oxy_at = oxy_at;
    s_fed_at = fed_at;
    if (time_valid()) {
        const long long now = static_cast<long long>(time(nullptr));
        if (s_oxy_at > 0 && now > s_oxy_at) {
            const int steps = static_cast<int>((now - s_oxy_at) / kOxyStepSec);
            s_oxygen -= steps;
            if (s_oxygen < 0) {
                s_oxygen = 0;
            }
            s_oxy_at += static_cast<long long>(steps) * kOxyStepSec;
        } else if (s_oxy_at <= 0) {
            s_oxy_at = now;
        }
        if (s_fed_at > 0 && now >= s_fed_at) {
            s_have_eat = true;
            s_since_eat = static_cast<float>(now - s_fed_at);
        }
        Save();
    }
#endif
}

void tank_care_poll(float dt_sec) {
    Tick(dt_sec);
#ifndef TANK_CARE_HOST
    static bool s_time_applied = false;
    if (!s_time_applied && time_valid()) {
        const long long now = static_cast<long long>(time(nullptr));
        if (s_oxy_at > 0 && now > s_oxy_at) {
            const int steps = static_cast<int>((now - s_oxy_at) / kOxyStepSec);
            s_oxygen -= steps;
            if (s_oxygen < 0) {
                s_oxygen = 0;
            }
            s_oxy_at += static_cast<long long>(steps) * kOxyStepSec;
        } else if (s_oxy_at <= 0) {
            s_oxy_at = now;
        }
        if (s_fed_at > 0 && now >= s_fed_at) {
            s_have_eat = true;
            s_since_eat = static_cast<float>(now - s_fed_at);
        }
        s_time_applied = true;
        Save();
    }
    ApplyClimate(aht20_ready(), aht20_temp_c(), aht20_humidity());
    ApplyHear(mic_live(), mic_noise_ready(), mic_noise_db(), dt_sec);
#endif
}

void tank_care_note_eaten() {
    s_have_eat = true;
    s_since_eat = 0;
#ifndef TANK_CARE_HOST
    if (time_valid()) {
        s_fed_at = static_cast<long long>(time(nullptr));
    }
#endif
    Save();
}

void tank_care_start_air() {
    s_airing = true;
    s_air_left = kAirSec;
}

bool tank_care_set(int pellets, int sense) {
    if (!(pellets == 2 || pellets == 4 || pellets == 6) || sense < 0 || sense > 2) {
        return false;
    }
    s_pellets = pellets;
    s_sense = sense;
    Save();
    return true;
}

int tank_care_pellets() { return s_pellets; }
int tank_care_sense() { return s_sense; }

const char* tank_care_sense_name() {
    if (s_sense <= 0) {
        return "low";
    }
    if (s_sense >= 2) {
        return "high";
    }
    return "mid";
}

int tank_care_oxygen() { return s_oxygen; }
bool tank_care_airing() { return s_airing; }

bool tank_care_hungry() {
    if (s_have_eat) {
        return s_since_eat >= static_cast<float>(kHungrySec);
    }
    return s_boot >= static_cast<float>(kHungrySec);
}

bool tank_care_low_air() { return s_oxygen < 40; }
bool tank_care_scared() { return s_scared; }
bool tank_care_loud() { return s_loud; }

const char* tank_care_health() {
    if (s_scared) {
        return "scare";
    }
    if (tank_care_low_air()) {
        return "lowair";
    }
    if (tank_care_hungry()) {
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
    if (!s_ready_temp) {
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
    if (!s_mic_live) {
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
    const float sec = s_have_eat ? s_since_eat : s_boot;
    return static_cast<int>(sec / 60.0f);
}

int tank_care_temp_tenths() { return static_cast<int>(s_temp * 10.0f + (s_temp >= 0 ? 0.5f : -0.5f)); }
int tank_care_humid() { return static_cast<int>(s_humid + 0.5f); }
bool tank_care_climate_ready() { return s_ready_temp; }

float tank_care_speed_scale() {
    if (s_scared) {
        return 1.8f;
    }
    float scale = 1.0f;
    if (s_cold) {
        scale *= 0.7f;
    } else if (s_hot) {
        scale *= 1.25f;
    }
    if (tank_care_hungry()) {
        scale *= 0.8f;
    }
    if (tank_care_low_air()) {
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

void tank_care_reset_for_test() { ResetState(); }

void tank_care_advance_for_test(int seconds) {
    if (seconds < 0) {
        return;
    }
    Tick(static_cast<float>(seconds));
}

void tank_care_set_climate_for_test(bool ready, float temp_c, float humid) {
    ApplyClimate(ready, temp_c, humid);
}

void tank_care_note_noise_for_test(bool live, bool ready, float db, float dt_sec) {
    ApplyHear(live, ready, db, dt_sec);
}
```

`main/CMakeLists.txt` 的 `SRCS` 在 `"tank.cpp"` 后加入一行 `"tank_care.cpp"`。

- [ ] **Step 4: 运行测试，确认通过**

Run: `c++ -std=c++17 -DTANK_CARE_HOST -Imain tools/test_tank_care.cpp main/tank_care.cpp -o /tmp/test_tank_care && /tmp/test_tank_care`

Expected: `PASS`

中灵敏度惊吓测试：底噪按 40 累计 2 秒后，53 比底噪高 13，大于阈值 12，应受惊。

- [ ] **Step 5: Commit**

```bash
git add main/tank_care.hpp main/tank_care.cpp main/CMakeLists.txt tools/test_tank_care.cpp
git commit -m "feat(tank): add care rules for oxygen, hunger, and health"
```

### Task 2: 鱼缸动作

**Files:**
- Modify: `main/tank.cpp`
- Modify: `main/tank.hpp`

- [ ] **Step 1: 增加请求接口**

`main/tank.hpp` 在 `tank_request_feed` 后增加：

```cpp
void tank_request_air();
```

`main/tank.cpp` 增加 `#include "tank_care.hpp"`，把 `kBubbleCount` 改成 `16`，并增加：

```cpp
std::atomic<uint8_t> s_air_req{0};
```

- [ ] **Step 2: 改气泡生成、绘制和喂食粒数**

把 `SpawnBubble` 换成：

```cpp
int BubbleCap() { return tank_care_airing() ? 16 : 8; }

int ActiveBubbles() {
    int n = 0;
    for (const Mover& b : s_bubbles) {
        if (b.on) {
            n += 1;
        }
    }
    return n;
}

void SpawnBubble(float x, float y) {
    if (ActiveBubbles() >= BubbleCap()) {
        return;
    }
    for (Mover& b : s_bubbles) {
        if (b.on) {
            continue;
        }
        b.on = true;
        b.x = x;
        b.y = y;
        b.vy = tank_care_airing() ? Randf(36.0f, 52.0f) : Randf(18.0f, 32.0f);
        return;
    }
}
```

`DrawAll` 里气泡绘制换成：

```cpp
        const Sprite* sp = assets_sprite(kSpBubble);
        if (tank_care_airing() && sp != nullptr) {
            b.prev = blit_tilt(sp, static_cast<int>(b.x) - sp->w, static_cast<int>(b.y) - sp->h, 0, 2);
        } else {
            b.prev = blit_image(sp, static_cast<int>(b.x) - 8, static_cast<int>(b.y) - 8);
        }
```

`tank_feed` 的 `if (++spawned >= 4)` 改成 `if (++spawned >= tank_care_pellets())`。

`tank_init` 末尾调用 `tank_care_init()`。

增加：

```cpp
void tank_request_air() { s_air_req.store(1); }
```

- [ ] **Step 3: 改鱼的目标和游速**

在 `UpdateFish` 里，把

```cpp
    const bool hungry = !f.leaving && SeekFood(f);
```

换成：

```cpp
    const bool scared = tank_care_scared() && !f.leaving;
    const bool hungry = !scared && !f.leaving && SeekFood(f);
    if (scared) {
        const float mid = static_cast<float>(kScreenW) * 0.5f;
        float side = f.x < mid ? static_cast<float>(kScreenW - 24) : 24.0f;
        if ((side > mid && f.x > static_cast<float>(kScreenW) - 48.0f) ||
            (side < mid && f.x < 48.0f)) {
            side = side > mid ? 24.0f : static_cast<float>(kScreenW - 24);
        }
        f.tx = side;
        f.ty = f.y;
    } else if (!hungry && !f.leaving) {
        if (tank_care_airing()) {
            float best = 1.0e9f;
            for (const Mover& b : s_bubbles) {
                if (!b.on) {
                    continue;
                }
                const float dx = b.x - f.x;
                const float dy = b.y - f.y;
                const float d = dx * dx + dy * dy;
                if (d < best) {
                    best = d;
                    f.tx = b.x;
                    f.ty = b.y;
                }
            }
        } else if (tank_care_loud()) {
            f.tx = f.x < static_cast<float>(kScreenW) * 0.5f ? 36.0f : static_cast<float>(kScreenW - 36);
            f.ty = f.y;
        } else if (tank_care_low_air()) {
            f.tx = f.x;
            f.ty = f.y;
            if (f.ty < 36.0f) {
                f.ty = 36.0f;
            } else if (f.ty > 72.0f) {
                f.ty = 72.0f;
            }
        } else if (tank_care_hungry()) {
            float best = 1.0e9f;
            float plant_x = f.x;
            for (const Plant& p : s_plants) {
                const float dx = static_cast<float>(p.x) - f.x;
                const float d = dx < 0 ? -dx : dx;
                if (d < best) {
                    best = d;
                    plant_x = static_cast<float>(p.x);
                }
            }
            if (best > 36.0f) {
                f.tx = plant_x;
            } else {
                f.tx = f.x;
            }
            f.ty = f.y;
        }
        if (!tank_care_airing() && !tank_care_low_air() &&
            std::strcmp(tank_care_climate(), "hot") == 0) {
            if (f.ty < 40.0f) {
                f.ty = 40.0f;
            } else if (f.ty > 120.0f) {
                f.ty = 120.0f;
            }
        }
    }
```

上面这段用到了 `kScreenW`，在 `tank.cpp` 增加 `#include "display.hpp"`（文件里已有该头文件则不要重复加）。再增加 `#include <cstring>`。

把后面的 `if (hungry)` 转向分支改成 `if (hungry || scared || tank_care_airing() || tank_care_loud() || tank_care_low_air() || tank_care_hungry())`，让这些目标也走现有的朝向和俯仰。

把 `float speed = 28.0f;` 改成 `float speed = 28.0f * tank_care_speed_scale();`。

吃到饲料处：

```cpp
                p.on = false;
                tank_care_note_eaten();
                SpawnBubble(f.x, f.y);
```

- [ ] **Step 4: 改水草、冒泡间隔和帧循环**

`tank_frame` 开头、处理喂食请求之前加入：

```cpp
    if (s_air_req.exchange(0) != 0) {
        tank_care_start_air();
    }
```

`tank_care_poll` 不放在 `tank_frame` 里。鱼缸没显示时，氧气和饥饿也要继续走，所以放到主循环每帧调用。

水草推进改成：

```cpp
        const float sway = std::strcmp(tank_care_climate(), "cold") == 0 ? 0.6f : 1.0f;
        p.phase += dt * p.speed * sway;
```

冒泡计时改成：

```cpp
    if (s_bubble_timer <= 0) {
        if (tank_care_airing()) {
            s_bubble_timer = Randf(0.18f, 0.36f);
        } else {
            s_bubble_timer = Randf(0.7f, 1.6f);
            if (tank_care_low_air()) {
                s_bubble_timer *= 2.0f;
            } else if (std::strcmp(tank_care_climate(), "hot") == 0) {
                s_bubble_timer *= 0.7f;
            }
        }
        SpawnBubble(Randf(20, 220), Randf(200, 236));
    }
```

- [ ] **Step 5: 编译**

Run: `source /Users/ming/esp/esp-idf-v5.5.2/export.sh && idf.py build`

Expected: `Project build complete`

- [ ] **Step 6: Commit**

```bash
git add main/tank.cpp main/tank.hpp
git commit -m "feat(tank): move fish with oxygen, hunger, and aeration"
```

### Task 3: 鱼缸场景打开麦克风

**Files:**
- Modify: `main/main.cpp`

- [ ] **Step 1: 进入鱼缸时启动采集**

把

```cpp
        if (scene != 3 && scene != 23) {
            mic_release();
        }
```

改成：

```cpp
        if (scene != 0 && scene != 3 && scene != 23) {
            mic_release();
        }
```

`main.cpp` 增加 `#include "tank_care.hpp"`。在 `aht20_poll();` 之后加入：

```cpp
        tank_care_poll(dt);
```

再把

```cpp
        if (scene == 0) {
            tank_frame(dt, entered);
```

改成：

```cpp
        if (scene == 0) {
            if (entered) {
                mic_on_enter();
            }
            mic_poll(dt);
            tank_care_poll(0);
            tank_frame(dt, entered);
```

长按喂食保持 `tank_feed()`，不要改成增氧。

- [ ] **Step 2: 编译**

Run: `source /Users/ming/esp/esp-idf-v5.5.2/export.sh && idf.py build`

Expected: `Project build complete`

- [ ] **Step 3: Commit**

```bash
git add main/main.cpp
git commit -m "feat(tank): listen for loud sounds while the tank is showing"
```

### Task 4: 状态接口和设置接口

**Files:**
- Modify: `main/pet_http.cpp`

- [ ] **Step 1: 扩大状态 JSON**

`pet_http.cpp` 增加 `#include "tank_care.hpp"`。

把 `StatusGet` 的 `char body[896];` 改成 `char body[1280];`。

把格式串末尾的

```cpp
                  "\"links\":%d,\"force\":%d,\"trail\":\"%s\"}",
```

改成：

```cpp
                  "\"links\":%d,\"force\":%d,\"trail\":\"%s\","
                  "\"health\":\"%s\",\"oxygen\":%d,\"fed_min\":%d,\"temp\":%s,\"humid\":%s,"
                  "\"climate\":\"%s\",\"air\":%d,\"hear\":\"%s\",\"pellets\":%d,\"sense\":\"%s\"}",
```

在参数列表的 `trail` 之后追加。先在 `StatusGet` 里准备：

```cpp
    char temp[12] = "null";
    char humid[8] = "null";
    if (tank_care_climate_ready()) {
        std::snprintf(temp, sizeof(temp), "%d", tank_care_temp_tenths());
        std::snprintf(humid, sizeof(humid), "%d", tank_care_humid());
    }
```

然后追加参数：

```cpp
                  tank_care_health(), tank_care_oxygen(), tank_care_fed_min(), temp, humid,
                  tank_care_climate(), tank_care_airing() ? 1 : 0, tank_care_hear(),
                  tank_care_pellets(), tank_care_sense_name()
```

- [ ] **Step 2: 增加 POST /air 和 POST /tank**

在 `FeedPost` 后面加入：

```cpp
esp_err_t AirPost(httpd_req_t* req) {
    if (s_scene.load() != 0) {
        httpd_resp_set_status(req, "409 Conflict");
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        return httpd_resp_sendstr(req, "现在不在鱼缸");
    }
    tank_request_air();
    return SendOk(req);
}

esp_err_t TankPost(httpd_req_t* req) {
    if (req->content_len == 0 || req->content_len > 96) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    char buf[97] = {};
    int got = 0;
    const int need = static_cast<int>(req->content_len);
    while (got < need) {
        const int r = httpd_req_recv(req, buf + got, need - got);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (r <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "没传完");
        }
        got += r;
    }
    buf[got] = 0;
    const int pellets = GrabNum(buf, "pellets", -1);
    const int sense = GrabNum(buf, "sense", -1);
    if (!tank_care_set(pellets, sense)) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "格式不对");
    }
    return SendOk(req);
}
```

`GrabNum` 定义在 `FeedPost` 之后。把 `AirPost` 和 `TankPost` 整段放到 `GrabNum` 函数结束之后、`CountPost` 之前。

在 `StartServer` 注册：

```cpp
    const httpd_uri_t air = {
        .uri = "/air", .method = HTTP_POST, .handler = AirPost, .user_ctx = nullptr};
    const httpd_uri_t tank = {
        .uri = "/tank", .method = HTTP_POST, .handler = TankPost, .user_ctx = nullptr};
```

并调用 `httpd_register_uri_handler` 注册这两个。`FeedPost` 保持只调用 `tank_request_feed()`。

- [ ] **Step 3: 编译**

Run: `source /Users/ming/esp/esp-idf-v5.5.2/export.sh && idf.py build`

Expected: `Project build complete`

- [ ] **Step 4: Commit**

```bash
git add main/pet_http.cpp
git commit -m "feat(http): expose tank health and aeration controls"
```

### Task 5: 鱼缸网页

**Files:**
- Modify: `main/pet_http.cpp`

- [ ] **Step 1: 改样式和鱼缸页**

在现有 `"#tank>button,#mochi>button{...}"` 后增加：

```cpp
    "#tank label{display:block;margin-top:14px;color:#b7aa96;font-size:14px}"
    "#tank select{display:block;width:100%;box-sizing:border-box;margin-top:6px;padding:12px;border:0;"
    "border-radius:12px;background:#2a241e;color:#f3e6cf;font-size:18px}"
```

把鱼缸 section 换成：

```cpp
    "<section id=tank hidden><h1>鱼缸</h1><p class=line id=tank_line>……</p>"
    "<p class=line id=tank_health>安稳</p>"
    "<p class=line id=tank_why></p>"
    "<p class=line id=tank_env></p>"
    "<button type=button onclick=\"act('feed')\">喂鱼</button>"
    "<button type=button onclick=\"airNow()\">增氧</button>"
    "<label>一次饲料<select id=tank_pellets>"
    "<option value=2>2</option><option value=4 selected>4</option><option value=6>6</option>"
    "</select></label>"
    "<label>吓跑灵敏度<select id=tank_sense>"
    "<option value=0>低</option><option value=1 selected>中</option><option value=2>高</option>"
    "</select></label>"
    "<small>屏幕停在鱼缸时，饲料从水面落下。长按机身按键也同样喂一次。健康、温度和氧气只显示在这里。</small></section>"
```

- [ ] **Step 2: 改页面脚本**

把 `paint` 里鱼缸分支：

```cpp
    "if(j.scene===0){show('tank');"
    "document.getElementById('tank_line').textContent=j.food>0?'饲料正从水面往下沉。':'三条鱼在缸里。点一下，撒一把饲料。'}"
```

换成：

```cpp
    "if(j.scene===0){show('tank');"
    "document.getElementById('tank_line').textContent=j.food>0?'饲料正从水面往下沉。':'三条鱼在缸里。点一下，撒一把饲料。';"
    "var hs={calm:'安稳',hungry:'饿了',lowair:'缺氧',cold:'偏冷',hot:'偏热',scare:'刚受惊'};"
    "document.getElementById('tank_health').textContent=hs[j.health]||'安稳';"
    "var why=j.fed_min+' 分钟没吃到饲料，氧气 '+j.oxygen;"
    "if(j.temp==null)why+='，温度还没读到';"
    "else why+='，'+(j.temp/10).toFixed(1)+'°C';"
    "if(j.hear==='scare')why+='，刚被吓到';"
    "else if(j.hear==='loud')why+='，有点吵';"
    "document.getElementById('tank_why').textContent=why;"
    "var env='';"
    "if(j.temp==null)env='温度还没读到';"
    "else env=(j.temp/10).toFixed(1)+'°C '+(j.climate==='cold'?'凉':j.climate==='hot'?'暖':'正好');"
    "if(j.humid==null)env+=' · 湿度还没读到';"
    "else env+=' · 湿度 '+j.humid+'%';"
    "var hear={none:'没听到麦克风',quiet:'安静',loud:'有点吵',scare:'刚被吓到'};"
    "env+=' · '+(hear[j.hear]||'没听到麦克风');"
    "document.getElementById('tank_env').textContent=env;"
    "document.getElementById('tank_pellets').value=String(j.pellets);"
    "document.getElementById('tank_sense').value=j.sense==='low'?'0':j.sense==='high'?'2':'1'}"
```

在 `function act` 后面加入：

```cpp
    "function airNow(){fetch('/air',{method:'POST'}).then(function(){setTimeout(pull,350)}).catch(fail)}"
    "function tankSave(){fetch('/tank',{method:'POST',headers:{'Content-Type':'application/json'},"
    "body:JSON.stringify({pellets:+document.getElementById('tank_pellets').value,"
    "sense:+document.getElementById('tank_sense').value})}).then(function(){setTimeout(pull,350)}).catch(fail)}"
    "document.getElementById('tank_pellets').onchange=tankSave;"
    "document.getElementById('tank_sense').onchange=tankSave;"
```

保留现有 `pulling` 判断，不要另加一轮询。

- [ ] **Step 3: 检查页面脚本**

Run:

```bash
python3 - <<'PY'
from pathlib import Path
text = Path("main/pet_http.cpp").read_text()
start = text.find('"</main><script>"')
end = text.find('"</script></body></html>"')
chunk = text[start:end]
parts = []
i = 0
while True:
    a = chunk.find('"', i)
    if a < 0:
        break
    b = a + 1
    buf = []
    while b < len(chunk):
        c = chunk[b]
        if c == '\\':
            buf.append(chunk[b:b+2])
            b += 2
            continue
        if c == '"':
            break
        buf.append(c)
        b += 1
    raw = ''.join(buf)
    parts.append(raw.replace('\\n', '\n').replace('\\"', '"').replace('\\\\', '\\'))
    i = b + 1
js = ''.join(parts)
js = js.split('<script>', 1)[-1]
Path('/tmp/fished_page.js').write_text(js)
print(len(js))
PY
node --check /tmp/fished_page.js
```

Expected: `node --check` 退出码 0。

- [ ] **Step 4: Commit**

```bash
git add main/pet_http.cpp
git commit -m "feat(http): show tank health on the device page"
```

### Task 6: 烧录并核对

**Files:**
- 无新文件

- [ ] **Step 1: 再跑主机测试和编译**

Run: `c++ -std=c++17 -DTANK_CARE_HOST -Imain tools/test_tank_care.cpp main/tank_care.cpp -o /tmp/test_tank_care && /tmp/test_tank_care`

Expected: `PASS`

Run: `source /Users/ming/esp/esp-idf-v5.5.2/export.sh && idf.py build`

Expected: `Project build complete`

- [ ] **Step 2: 烧录**

Run: `source /Users/ming/esp/esp-idf-v5.5.2/export.sh && idf.py -p /dev/cu.usbmodem2101 flash`

Expected: `Hash of data verified`，随后硬复位。打开串口会复位芯片，烧录之外不要再打开串口。

- [ ] **Step 3: 等 Wi-Fi 后只请求一次页面和一次状态**

等待约 12 秒。先请求上次地址；若连不上，不要打开串口，改查当前局域网地址后再请求一次。

Run: `curl -sS -m 15 -o /tmp/fished_tank.html -w "%{http_code} %{size_download}\n" http://172.25.20.136/`

Expected: `200`，正文包含 `增氧` 和 `tank_health`。

Run: `curl -sS -m 8 http://172.25.20.136/status`

Expected: JSON 含 `health`、`oxygen`、`fed_min`、`climate`、`hear`、`pellets`、`sense`。

- [ ] **Step 4: 在浏览器打开鱼缸页**

用浏览器工具打开设备页，确认能看到健康、原因、温度或「温度还没读到」、湿度、声音、喂鱼、增氧、饲料量和灵敏度。点一次增氧，再请求一次 `/status`，确认 `air` 为 1。不要连续刷新页面。

不在鱼缸场景时 `POST /air` 应返回 409。可先短按切走场景再请求一次，然后再切回鱼缸。短按仍然切换场景。长按仍然喂食。屏幕上不应出现健康、温度或氧气文字。

40 分钟饥饿和氧气降到 40 以下由主机测试覆盖规则；板上这一步只确认页面和增氧。拍手惊吓、普通说话不惊吓，留给有麦克风时的现场确认。

- [ ] **Step 5: Commit**

这一步没有新的代码改动。若前面的提交按用户要求跳过了，这里也不要自行提交。
