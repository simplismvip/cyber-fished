#include "pendulum_scene.hpp"

#include "display.hpp"
#include "fx.hpp"

#include <nvs.h>

#include <esp_log.h>
#include <esp_timer.h>

#include <atomic>
#include <cmath>
#include <cstring>

namespace {

constexpr const char* kTag = "pendulum";
constexpr int kMaxLinks = 4;
constexpr int kTrail = 320;
constexpr float kG = 9.8f;
// 和预览同一套起摆。适中（力度 1）就是已经看过的那版。
constexpr float kScale[] = {0.55f, 1.0f, 1.22f};
constexpr uint32_t kDefaultTrail = (140u << 16) | (190u << 8) | 255u;

struct Pose {
    float length;
    int x;
    int y;
    float th[kMaxLinks];
};

// 支点靠上，每节才有地方加长。四节从 30 加到 42，两节、三节一起加长。
constexpr Pose kPose[] = {
    {62.0f, 120, 58, {2.2f, 0.9f, 0.0f, 0.0f}},
    {50.0f, 120, 44, {2.1f, 0.4f, -1.1f, 0.0f}},
    {42.0f, 120, 32, {2.1f, 0.45f, -0.85f, 0.55f}},
};

constexpr uint8_t kBob[kMaxLinks][3] = {
    {255, 214, 140},
    {255, 176, 120},
    {255, 148, 132},
    {255, 244, 220},
};

struct Point {
    int16_t x;
    int16_t y;
};

std::atomic<uint8_t> s_links{4};
std::atomic<uint8_t> s_force{1};
std::atomic<uint32_t> s_trail{kDefaultTrail};
std::atomic<uint32_t> s_epoch{0};
std::atomic<bool> s_ready{false};

float s_th[kMaxLinks];
float s_w[kMaxLinks];
Point s_trail_pts[kTrail];
int s_trail_n = 0;
int s_trail_at = 0;
bool s_slow = false;

int ClampLinks(int links) {
    if (links < 2) {
        return 2;
    }
    if (links > 4) {
        return 4;
    }
    return links;
}

int ClampForce(int force) {
    if (force < 0) {
        return 0;
    }
    if (force > 2) {
        return 2;
    }
    return force;
}

void Remember() {
    nvs_handle_t handle = 0;
    if (nvs_open("pend", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u8(handle, "n", s_links.load());
    nvs_set_u8(handle, "f", s_force.load());
    nvs_set_u32(handle, "ink", s_trail.load());
    nvs_commit(handle);
    nvs_close(handle);
}

void Ensure() {
    if (s_ready.load()) {
        return;
    }
    uint8_t links = 4;
    uint8_t force = 1;
    uint32_t ink = kDefaultTrail;
    nvs_handle_t handle = 0;
    if (nvs_open("pend", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "n", &links);
        nvs_get_u8(handle, "f", &force);
        nvs_get_u32(handle, "ink", &ink);
        nvs_close(handle);
    }
    s_links.store(static_cast<uint8_t>(ClampLinks(links)));
    s_force.store(static_cast<uint8_t>(ClampForce(force)));
    s_trail.store(ink);
    s_ready.store(true);
}

void PushTrail(int x, int y) {
    s_trail_pts[s_trail_at] = {static_cast<int16_t>(x), static_cast<int16_t>(y)};
    s_trail_at = (s_trail_at + 1) % kTrail;
    if (s_trail_n < kTrail) {
        ++s_trail_n;
    }
}

void ClearTrail() {
    s_trail_n = 0;
    s_trail_at = 0;
}

void Accel(const float* th, const float* w, int n, float* acc) {
    float coef[kMaxLinks];
    float sine[kMaxLinks][kMaxLinks];
    float mass[kMaxLinks][kMaxLinks];
    for (int i = 0; i < n; ++i) {
        coef[i] = static_cast<float>(n - i);
    }
    for (int i = 0; i < n; ++i) {
        for (int j = i; j < n; ++j) {
            const float diff = th[i] - th[j];
            const float sv = std::sinf(diff);
            const float cv = std::cosf(diff);
            sine[i][j] = sv;
            sine[j][i] = -sv;
            mass[i][j] = mass[j][i] = coef[j] * cv;
        }
    }
    float rhs[kMaxLinks];
    for (int i = 0; i < n; ++i) {
        float kinetic = 0.0f;
        float moved = 0.0f;
        for (int j = 0; j < n; ++j) {
            if (i == j) {
                continue;
            }
            const float couple = coef[i > j ? i : j];
            const float sv = sine[i][j];
            kinetic += w[i] * (-couple * sv) * w[j];
            moved += couple * sv * (w[j] - w[i]) * w[j];
        }
        rhs[i] = kinetic - moved - coef[i] * kG * std::sinf(th[i]);
    }
    float aug[kMaxLinks][kMaxLinks + 1];
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            aug[i][j] = mass[i][j];
        }
        aug[i][n] = rhs[i];
    }
    for (int col = 0; col < n; ++col) {
        int pivot = col;
        float best = std::fabs(aug[col][col]);
        for (int row = col + 1; row < n; ++row) {
            const float mag = std::fabs(aug[row][col]);
            if (mag > best) {
                best = mag;
                pivot = row;
            }
        }
        if (pivot != col) {
            for (int j = col; j <= n; ++j) {
                const float tmp = aug[col][j];
                aug[col][j] = aug[pivot][j];
                aug[pivot][j] = tmp;
            }
        }
        float scale = aug[col][col];
        if (std::fabs(scale) < 1.0e-6f) {
            scale = 1.0e-6f;
        }
        const float inv = 1.0f / scale;
        for (int j = col; j <= n; ++j) {
            aug[col][j] *= inv;
        }
        for (int row = 0; row < n; ++row) {
            if (row == col) {
                continue;
            }
            const float factor = aug[row][col];
            if (factor == 0.0f) {
                continue;
            }
            for (int j = col; j <= n; ++j) {
                aug[row][j] -= factor * aug[col][j];
            }
        }
    }
    for (int i = 0; i < n; ++i) {
        acc[i] = aug[i][n];
    }
}

void Rk4(int n, float dt) {
    float a1[kMaxLinks];
    float a2[kMaxLinks];
    float a3[kMaxLinks];
    float a4[kMaxLinks];
    float t2[kMaxLinks];
    float w2[kMaxLinks];
    float t3[kMaxLinks];
    float w3[kMaxLinks];
    float t4[kMaxLinks];
    float w4[kMaxLinks];
    Accel(s_th, s_w, n, a1);
    for (int i = 0; i < n; ++i) {
        t2[i] = s_th[i] + 0.5f * dt * s_w[i];
        w2[i] = s_w[i] + 0.5f * dt * a1[i];
    }
    Accel(t2, w2, n, a2);
    for (int i = 0; i < n; ++i) {
        t3[i] = s_th[i] + 0.5f * dt * w2[i];
        w3[i] = s_w[i] + 0.5f * dt * a2[i];
    }
    Accel(t3, w3, n, a3);
    for (int i = 0; i < n; ++i) {
        t4[i] = s_th[i] + dt * w3[i];
        w4[i] = s_w[i] + dt * a3[i];
    }
    Accel(t4, w4, n, a4);
    for (int i = 0; i < n; ++i) {
        s_th[i] += dt * (s_w[i] + 2.0f * w2[i] + 2.0f * w3[i] + w4[i]) / 6.0f;
        s_w[i] += dt * (a1[i] + 2.0f * a2[i] + 2.0f * a3[i] + a4[i]) / 6.0f;
    }
}

void Joints(int n, int* xs, int* ys) {
    const Pose& pose = kPose[n - 2];
    float x = static_cast<float>(pose.x);
    float y = static_cast<float>(pose.y);
    xs[0] = pose.x;
    ys[0] = pose.y;
    for (int i = 0; i < n; ++i) {
        x += pose.length * std::sinf(s_th[i]);
        y += pose.length * std::cosf(s_th[i]);
        xs[i + 1] = static_cast<int>(std::lround(x));
        ys[i + 1] = static_cast<int>(std::lround(y));
    }
}

void Seed() {
    const int n = s_links.load();
    const int force = s_force.load();
    const Pose& pose = kPose[n - 2];
    const float scale = kScale[force];
    for (int i = 0; i < n; ++i) {
        s_th[i] = pose.th[i] * scale;
        s_w[i] = 0.0f;
    }
    ClearTrail();
    ESP_LOGI(kTag, "开摆 %d 节 力度 %d", n, force);
}

void Disc(int x, int y, int r, uint16_t color) {
    for (int yy = y - r; yy <= y + r; ++yy) {
        for (int xx = x - r; xx <= x + r; ++xx) {
            const int dx = xx - x;
            const int dy = yy - y;
            if (dx * dx + dy * dy <= r * r) {
                Plot(xx, yy, color);
            }
        }
    }
}

int BobSlot(int n, int i) {
    if (n == 2) {
        return i == 0 ? 0 : 3;
    }
    if (n == 3) {
        return i == 2 ? 3 : i;
    }
    return i;
}

void Draw(int n) {
    std::memset(display_fb(), 0, static_cast<size_t>(kScreenW * kScreenH) * sizeof(uint16_t));
    const uint32_t ink = s_trail.load();
    const int tr = static_cast<int>((ink >> 16) & 255);
    const int tg = static_cast<int>((ink >> 8) & 255);
    const int tb = static_cast<int>(ink & 255);
    const int start = (s_trail_at - s_trail_n + kTrail) % kTrail;
    int prev_x = 0;
    int prev_y = 0;
    bool has_prev = false;
    for (int i = 0; i < s_trail_n; ++i) {
        const Point pt = s_trail_pts[(start + i) % kTrail];
        const float along = s_trail_n <= 1 ? 1.0f : static_cast<float>(i) / static_cast<float>(s_trail_n - 1);
        const float gain = 0.18f + 0.82f * along * along;
        const uint16_t color = Rgb565(static_cast<uint8_t>(tr * gain), static_cast<uint8_t>(tg * gain),
                                      static_cast<uint8_t>(tb * gain));
        if (has_prev) {
            Line(prev_x, prev_y, pt.x, pt.y, color);
        }
        prev_x = pt.x;
        prev_y = pt.y;
        has_prev = true;
    }
    int xs[kMaxLinks + 1];
    int ys[kMaxLinks + 1];
    Joints(n, xs, ys);
    const uint16_t rod = Rgb565(210, 218, 228);
    for (int i = 0; i < n; ++i) {
        AddLine(xs[i], ys[i], xs[i + 1], ys[i + 1], rod, 2);
    }
    Disc(xs[0], ys[0], 3, Rgb565(230, 236, 242));
    for (int i = 0; i < n; ++i) {
        const int slot = BobSlot(n, i);
        const uint16_t color = Rgb565(kBob[slot][0], kBob[slot][1], kBob[slot][2]);
        Disc(xs[i + 1], ys[i + 1], i == n - 1 ? 8 : 6, color);
    }
}

}  // namespace

void pendulum_set(int links, int force) {
    Ensure();
    bool changed = false;
    if (links >= 0) {
        const uint8_t next = static_cast<uint8_t>(ClampLinks(links));
        if (next != s_links.load()) {
            s_links.store(next);
            changed = true;
        }
    }
    if (force >= 0) {
        const uint8_t next = static_cast<uint8_t>(ClampForce(force));
        if (next != s_force.load()) {
            s_force.store(next);
            changed = true;
        }
    }
    if (!changed) {
        return;
    }
    Remember();
    s_epoch.fetch_add(1);
}

void pendulum_trail_apply(uint8_t r, uint8_t g, uint8_t b) {
    Ensure();
    s_trail.store((static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b);
    Remember();
}

void pendulum_status(int* links, int* force, uint8_t* r, uint8_t* g, uint8_t* b) {
    Ensure();
    const uint32_t ink = s_trail.load();
    if (links != nullptr) {
        *links = s_links.load();
    }
    if (force != nullptr) {
        *force = s_force.load();
    }
    if (r != nullptr) {
        *r = static_cast<uint8_t>((ink >> 16) & 255);
    }
    if (g != nullptr) {
        *g = static_cast<uint8_t>((ink >> 8) & 255);
    }
    if (b != nullptr) {
        *b = static_cast<uint8_t>(ink & 255);
    }
}

void pendulum_frame(float dt_sec) {
    const int64_t t0 = esp_timer_get_time();
    Ensure();
    static uint32_t seen = 0;
    static bool primed = false;
    const uint32_t epoch = s_epoch.load();
    if (!primed || epoch != seen) {
        Seed();
        primed = true;
        seen = epoch;
    }
    const int n = s_links.load();
    int steps = static_cast<int>(dt_sec / 0.01f + 0.5f);
    if (steps < 1) {
        steps = 1;
    }
    if (steps > 6) {
        steps = 6;
    }
    int xs[kMaxLinks + 1];
    int ys[kMaxLinks + 1];
    for (int s = 0; s < steps; ++s) {
        Rk4(n, 0.01f);
        Joints(n, xs, ys);
        PushTrail(xs[n], ys[n]);
    }
    Draw(n);
    display_flush_full();
    const int64_t us = esp_timer_get_time() - t0;
    if (!s_slow && us > 45000) {
        s_slow = true;
        ESP_LOGW(kTag, "一帧 %lld us", static_cast<long long>(us));
    }
}
