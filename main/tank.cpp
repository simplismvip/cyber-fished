#include "tank.hpp"

#include "assets.hpp"
#include "blit.hpp"
#include "display.hpp"
#include "tank_care.hpp"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>

#include <atomic>
#include <cmath>
#include <cstring>

namespace {

constexpr int kFishCount = 3;
// 水母图是 26×34，绘制时放大一倍。鱼改用完整图，完整图正好是现在小图的两倍。
constexpr int kJellyScale = 2;
constexpr int kPelletCount = 6;
constexpr int kBubbleCount = 16;
constexpr int kPlantCount = 4;

struct Actor {
    Rect prev;
};

struct Fish : Actor {
    float x = 0;
    float y = 0;
    float vx = 0;
    float vy = 0;
    float tx = 0;
    float ty = 0;
    float pitch = 0;
    float pitch_target = 0;
    float pitch_wander = 1;
    float stay = 0;
    float turn = 0;
    float bob = 0;
    int phase = 0;
    int kind = 0;
    bool on = false;
    bool small = true;
    bool facing_right = true;
    bool turning = false;
    bool turn_flipped = false;
    bool leaving = false;
    bool scare_latched = false;
    float scare_tx = 0;
};

struct Mover : Actor {
    float x = 0;
    float y = 0;
    float vy = 0;
    bool on = false;
};

struct Plant : Actor {
    int x = 0;
    int y = 0;
    int id = kSpPlantA;
    float phase = 0;
    int amp = 8;
    float speed = 70;
};

struct Jelly : Actor {
    float x = 0;
    float y = 0;
    float phase = 0;
    float cycle = 1.6f;
    float pulse_at = 0.72f;
    float rise = 22;
    float sink = 5;
    float lean = 0.28f;
    int lean_sign = 1;
    int pulses_left = 0;
    int frame = 0;
    bool on = false;
    bool leaving = false;
};

Fish s_fish[kFishCount];
Mover s_pellets[kPelletCount];
Mover s_bubbles[kBubbleCount];
Plant s_plants[kPlantCount];
Jelly s_jelly;
int s_next_kind = 0;
float s_enter_in = 0.4f;
float s_jelly_wait = 8;
float s_bubble_timer = 0.4f;
int s_frames = 0;
float s_fps_acc = 0;
std::atomic<uint8_t> s_feed_req{0};
std::atomic<uint8_t> s_air_req{0};

float Randf(float a, float b) {
    return a + (static_cast<float>(esp_random()) / 4294967295.0f) * (b - a);
}

int SpriteFor(const Fish& f) { return f.kind * 2 + (f.small ? 1 : 0); }

void Restore(Actor& a) {
    if (a.prev.valid) {
        display_restore(a.prev.x, a.prev.y, a.prev.w, a.prev.h);
    }
}

void Invalidate(Actor& a) { a.prev.valid = false; }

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

void PushApart(Fish& f, float dt) {
    for (const Fish& o : s_fish) {
        if (&o == &f || !o.on) {
            continue;
        }
        const float dx = f.x - o.x;
        const float dy = f.y - o.y;
        const float d = sqrtf(dx * dx + dy * dy);
        if (d < 44.0f && d > 0.5f) {
            f.x += dx / d * 44.0f * dt;
            f.y += dy / d * 44.0f * dt;
        }
    }
}

bool SeekFood(Fish& f) {
    float best = 110.0f;
    const Mover* found = nullptr;
    for (const Mover& p : s_pellets) {
        if (!p.on) {
            continue;
        }
        const float dx = p.x - f.x;
        const float dy = p.y - f.y;
        const float d = sqrtf(dx * dx + dy * dy);
        if (d < best) {
            best = d;
            found = &p;
        }
    }
    if (found == nullptr) {
        return false;
    }
    f.tx = found->x;
    f.ty = found->y;
    return true;
}

float ClampPitch(float p) {
    if (p > 0.38f) {
        return 0.38f;
    }
    if (p < -0.38f) {
        return -0.38f;
    }
    return p;
}

void EnterFish(Fish& f) {
    f.on = true;
    f.small = false;
    f.kind = s_next_kind % 4;
    s_next_kind += 1;
    f.facing_right = (esp_random() & 1) != 0;
    f.y = Randf(48.0f, 196.0f);
    f.x = f.facing_right ? -48.0f : static_cast<float>(kScreenW + 48);
    f.pitch = Randf(-0.2f, 0.2f);
    f.pitch_target = f.pitch;
    f.pitch_wander = Randf(1.2f, 2.4f);
    f.turning = false;
    f.turn_flipped = false;
    f.turn = 0;
    f.leaving = false;
    f.scare_latched = false;
    f.scare_tx = 0;
    f.stay = Randf(9.0f, 15.0f);
    f.bob = Randf(0, 6.0f);
    f.phase = static_cast<int>(esp_random() & 255);
    f.prev.valid = false;
}

int ActiveCount() {
    int n = 0;
    for (const Fish& f : s_fish) {
        if (f.on) {
            n += 1;
        }
    }
    return n;
}

void ConsiderEnter(float dt) {
    s_enter_in -= dt;
    if (s_enter_in > 0 || ActiveCount() >= kFishCount) {
        return;
    }
    for (Fish& f : s_fish) {
        if (f.on) {
            continue;
        }
        EnterFish(f);
        s_enter_in = Randf(1.7f, 2.6f);
        return;
    }
}

void UpdateFish(Fish& f, float dt) {
    if (!f.on) {
        return;
    }
    f.bob += dt * 1.5f;
    f.phase = (f.phase + static_cast<int>(dt * 520.0f)) & 255;
    f.pitch += (f.pitch_target - f.pitch) * dt * 2.2f;
    f.pitch = ClampPitch(f.pitch);

    if (!tank_care_scared()) {
        f.scare_latched = false;
    }
    const bool scared = tank_care_scared() && !f.leaving;
    const bool hungry = !scared && !f.leaving && SeekFood(f);
    const bool hot_band = !tank_care_airing() && !tank_care_low_air() &&
                          std::strcmp(tank_care_climate(), "hot") == 0;
    if (scared) {
        const float left = 24.0f;
        const float right = static_cast<float>(kScreenW - 24);
        const float mid = static_cast<float>(kScreenW) * 0.5f;
        if (!f.scare_latched) {
            f.scare_tx = f.x < mid ? right : left;
            f.scare_latched = true;
        }
        if (f.scare_tx > mid) {
            if (f.x > static_cast<float>(kScreenW) - 48.0f) {
                f.scare_tx = left;
            }
        } else if (f.x < 48.0f) {
            f.scare_tx = right;
        }
        f.tx = f.scare_tx;
        f.ty = f.y;
    } else if (!hungry && !f.leaving) {
        bool care_target = false;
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
                    care_target = true;
                }
            }
        } else if (tank_care_loud()) {
            f.tx = f.x < static_cast<float>(kScreenW) * 0.5f ? 36.0f : static_cast<float>(kScreenW - 36);
            f.ty = f.y;
            care_target = true;
        } else if (tank_care_low_air()) {
            f.tx = f.x;
            f.ty = f.y;
            if (f.ty < 36.0f) {
                f.ty = 36.0f;
            } else if (f.ty > 72.0f) {
                f.ty = 72.0f;
            }
            care_target = true;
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
            care_target = true;
        }
        if (hot_band) {
            if (!care_target) {
                f.tx = f.x;
                f.ty = f.y;
            }
            if (f.ty < 40.0f) {
                f.ty = 40.0f;
            } else if (f.ty > 120.0f) {
                f.ty = 120.0f;
            }
        }
    }
    if (!f.turning) {
        const bool care_steer =
            !f.leaving && (tank_care_airing() || tank_care_loud() || tank_care_low_air() ||
                           tank_care_hungry() || hot_band);
        if (hungry || scared || care_steer) {
            const bool food_right = f.tx >= f.x;
            if (food_right != f.facing_right) {
                f.turning = true;
                f.turn = 0;
                f.turn_flipped = false;
            } else {
                f.pitch_target = ClampPitch(atan2f(f.ty - f.y, fabsf(f.tx - f.x) + 8.0f));
            }
        } else if (!f.leaving) {
            f.pitch_wander -= dt;
            if (f.pitch_wander <= 0) {
                f.pitch_target = Randf(-0.34f, 0.34f);
                f.pitch_wander = Randf(1.4f, 3.0f);
            }
            f.stay -= dt;
            if (f.stay <= 0) {
                f.leaving = true;
            }
        }
        if (!f.leaving && !f.turning) {
            if (f.y < 48.0f) {
                f.pitch_target = Randf(0.16f, 0.36f);
            } else if (f.y > kScreenH - 48.0f) {
                f.pitch_target = Randf(-0.36f, -0.16f);
            }
            const bool hit_side =
                (f.facing_right && f.x > kScreenW - 48.0f) || (!f.facing_right && f.x < 48.0f);
            if (hit_side) {
                f.turning = true;
                f.turn = 0;
                f.turn_flipped = false;
            }
        }
    }

    float speed = 28.0f * tank_care_speed_scale();
    if (f.turning) {
        f.turn += dt / 0.42f;
        const float turn_u = f.turn > 1.0f ? 1.0f : f.turn;
        const float dip = sinf(turn_u * 3.1415926f);
        speed *= 1.0f - 0.82f * dip;
        if (!f.turn_flipped && f.turn >= 0.5f) {
            f.facing_right = !f.facing_right;
            f.turn_flipped = true;
            f.pitch_target = Randf(-0.28f, 0.28f);
        }
        if (f.turn >= 1.0f) {
            f.turning = false;
            f.turn = 0;
            f.turn_flipped = false;
        }
    }

    const float dir = f.facing_right ? 1.0f : -1.0f;
    f.vx = dir * cosf(f.pitch) * speed;
    f.vy = sinf(f.pitch) * speed;
    f.x += f.vx * dt;
    f.y += f.vy * dt;
    if (!f.leaving) {
        PushApart(f, dt);
        if (f.y < 32.0f) {
            f.y = 32.0f;
            f.pitch_target = fabsf(f.pitch_target);
        } else if (f.y > kScreenH - 32.0f) {
            f.y = static_cast<float>(kScreenH - 32);
            f.pitch_target = -fabsf(f.pitch_target);
        }
    }
    if (f.leaving && (f.x < -72.0f || f.x > kScreenW + 72.0f)) {
        f.on = false;
        f.prev.valid = false;
        s_enter_in = Randf(0.8f, 1.6f);
    }

    if (hungry) {
        for (Mover& p : s_pellets) {
            if (!p.on) {
                continue;
            }
            const float ex = p.x - f.x;
            const float ey = p.y - f.y;
            if (ex * ex + ey * ey < 28.0f * 28.0f) {
                p.on = false;
                tank_care_note_eaten();
                SpawnBubble(f.x, f.y);
            }
        }
    }
}

int JellyBody(bool height) {
    const Sprite* sp = assets_sprite(kSpJelly0);
    const int n = sp != nullptr ? (height ? sp->h : sp->w) : (height ? 34 : 26);
    return n * kJellyScale;
}

float NextJellyWait() {
    const float r = Randf(0.0f, 1.0f);
    if (r < 0.22f) {
        return Randf(7.0f, 16.0f);
    }
    if (r < 0.78f) {
        return Randf(18.0f, 42.0f);
    }
    return Randf(42.0f, 78.0f);
}

void BeginJellyCycle() {
    s_jelly.cycle = s_jelly.leaving ? Randf(0.9f, 1.3f) : Randf(1.15f, 2.35f);
    s_jelly.pulse_at = s_jelly.leaving ? Randf(0.35f, 0.5f) : Randf(0.64f, 0.84f);
    s_jelly.rise = s_jelly.leaving ? Randf(28.0f, 42.0f) : Randf(16.0f, 34.0f);
    s_jelly.sink = s_jelly.leaving ? 0.0f : Randf(2.0f, 8.0f);
    const int body_w = JellyBody(false);
    if (s_jelly.x < static_cast<float>(body_w)) {
        s_jelly.lean_sign = 1;
    } else if (s_jelly.x > static_cast<float>(kScreenW - body_w * 2)) {
        s_jelly.lean_sign = -1;
    }
    s_jelly.lean = Randf(0.22f, 0.40f) * static_cast<float>(s_jelly.lean_sign);
    s_jelly.phase = 0;
}

void SpawnJelly() {
    s_jelly.on = true;
    s_jelly.leaving = false;
    const int body_w = JellyBody(false);
    s_jelly.x = Randf(8.0f, static_cast<float>(kScreenW - body_w - 8));
    s_jelly.y = static_cast<float>(kScreenH + 2);
    s_jelly.pulses_left = 5 + static_cast<int>(esp_random() % 7);
    s_jelly.lean_sign = (esp_random() & 1) != 0 ? 1 : -1;
    s_jelly.prev.valid = false;
    BeginJellyCycle();
    s_jelly.phase = s_jelly.pulse_at;
}

void UpdateJelly(float dt) {
    if (!s_jelly.on) {
        s_jelly_wait -= dt;
        if (s_jelly_wait <= 0) {
            SpawnJelly();
        }
        return;
    }
    s_jelly.phase += dt / s_jelly.cycle;
    if (s_jelly.phase >= 1.0f) {
        s_jelly.phase -= 1.0f;
        if (s_jelly.pulses_left > 0) {
            s_jelly.pulses_left -= 1;
        }
        if (s_jelly.pulses_left <= 0) {
            s_jelly.leaving = true;
        }
        BeginJellyCycle();
    }
    const bool pulsing = s_jelly.phase >= s_jelly.pulse_at;
    if (pulsing) {
        const float span = 1.0f - s_jelly.pulse_at;
        const float u = (s_jelly.phase - s_jelly.pulse_at) / span;
        const float window = span * s_jelly.cycle;
        const float speed = s_jelly.rise * 1.5707963f / window;
        const float dy = speed * sinf(u * 3.1415926f) * dt;
        s_jelly.y -= dy;
        s_jelly.x += dy * s_jelly.lean;
        const int step = static_cast<int>(sinf(u * 3.1415926f) * 2.99f);
        s_jelly.frame = 4 + step;
    } else {
        float sink = s_jelly.sink;
        if (!s_jelly.leaving && s_jelly.y > kScreenH * 0.5f) {
            sink *= 0.35f;
        }
        s_jelly.y += sink * dt;
        s_jelly.x += sink * dt * s_jelly.lean * 0.4f;
        const int step = static_cast<int>((s_jelly.phase / s_jelly.pulse_at) * 4.0f);
        s_jelly.frame = step > 3 ? 3 : step;
    }
    const int body_w = JellyBody(false);
    const float max_x = static_cast<float>(kScreenW - body_w - 4);
    if (s_jelly.x < 4.0f) {
        s_jelly.x = 4.0f;
    } else if (s_jelly.x > max_x) {
        s_jelly.x = max_x;
    }
    const float h = static_cast<float>(JellyBody(true));
    if (s_jelly.y < -h - 6.0f || s_jelly.y > kScreenH + h) {
        s_jelly.on = false;
        s_jelly.leaving = false;
        s_jelly.prev.valid = false;
        s_jelly_wait = NextJellyWait();
    }
}

void DrawJelly() {
    if (!s_jelly.on) {
        s_jelly.prev.valid = false;
        return;
    }
    const int frame = s_jelly.frame < 0 ? 0 : (s_jelly.frame > 7 ? 7 : s_jelly.frame);
    const Sprite* sp = assets_sprite(kSpJelly0 + frame);
    if (sp == nullptr) {
        return;
    }
    const int lean_q8 = static_cast<int>(s_jelly.lean * 256.0f);
    s_jelly.prev = blit_tilt(sp, static_cast<int>(s_jelly.x), static_cast<int>(s_jelly.y), lean_q8,
                             kJellyScale);
}

void DrawFish(Fish& f) {
    if (!f.on) {
        f.prev.valid = false;
        return;
    }
    const Sprite* sp = assets_sprite(SpriteFor(f));
    if (sp == nullptr) {
        return;
    }
    const float squash = 1.0f - 0.18f * sinf(f.turn * 3.1415926f);
    const int squash_q8 = static_cast<int>(squash * 256.0f);
    const int dw = (sp->w * squash_q8) >> 8;
    const float bob = sinf(f.bob) * 2.4f;
    const int dx = static_cast<int>(f.x) - dw / 2;
    const int dy = static_cast<int>(f.y + bob) - sp->h / 2;
    int pitch = static_cast<int>(f.pitch * 8.0f);
    if (pitch > 6) {
        pitch = 6;
    }
    if (pitch < -6) {
        pitch = -6;
    }
    f.prev = blit_fish(sp, dx, dy, f.facing_right, f.phase, 10, squash_q8, pitch);
}

void DrawAll() {
    for (Plant& p : s_plants) {
        const Sprite* sp = assets_sprite(p.id);
        p.prev = blit_shear(sp, p.x, p.y, static_cast<int>(p.phase) & 255, p.amp);
    }
    DrawJelly();
    for (Fish& f : s_fish) {
        DrawFish(f);
    }
    for (Mover& b : s_bubbles) {
        if (!b.on) {
            b.prev.valid = false;
            continue;
        }
        const Sprite* sp = assets_sprite(kSpBubble);
        if (tank_care_airing() && sp != nullptr) {
            b.prev = blit_tilt(sp, static_cast<int>(b.x) - sp->w, static_cast<int>(b.y) - sp->h, 0, 2);
        } else {
            b.prev = blit_image(sp, static_cast<int>(b.x) - 8, static_cast<int>(b.y) - 8);
        }
    }
    for (Mover& p : s_pellets) {
        if (!p.on) {
            p.prev.valid = false;
            continue;
        }
        const Sprite* sp = assets_sprite(kSpPellet);
        p.prev = blit_image(sp, static_cast<int>(p.x) - 4, static_cast<int>(p.y) - 4);
    }
}

}  // namespace

void tank_init() {
    s_next_kind = 0;
    s_enter_in = 0.2f;
    s_jelly.on = false;
    s_jelly_wait = Randf(6.0f, 18.0f);
    const int plant_x[kPlantCount] = {6, 70, 148, 196};
    const int plant_id[kPlantCount] = {kSpPlantA, kSpPlantB, kSpPlantA, kSpPlantB};
    for (int i = 0; i < kPlantCount; ++i) {
        const Sprite* sp = assets_sprite(plant_id[i]);
        s_plants[i].id = plant_id[i];
        s_plants[i].x = plant_x[i];
        s_plants[i].y = sp != nullptr ? kScreenH - sp->h + 4 : 170;
        s_plants[i].amp = plant_id[i] == kSpPlantA ? 12 : 7;
        s_plants[i].speed = plant_id[i] == kSpPlantA ? 74.0f + i * 8.0f : 52.0f + i * 6.0f;
        s_plants[i].phase = i * 70.0f;
    }
    for (int i = 0; i < 4; ++i) {
        SpawnBubble(Randf(30, 210), Randf(40, 180));
    }
    tank_care_init();
}

void tank_request_feed() { s_feed_req.store(1); }

void tank_request_air() { s_air_req.store(1); }

int tank_food_count() {
    int n = 0;
    for (const Mover& p : s_pellets) {
        if (p.on) {
            ++n;
        }
    }
    return n;
}

void tank_feed() {
    int spawned = 0;
    for (Mover& p : s_pellets) {
        if (p.on) {
            continue;
        }
        p.on = true;
        p.x = Randf(36.0f, 200.0f);
        p.y = Randf(6.0f, 18.0f);
        p.vy = Randf(28.0f, 46.0f);
        if (++spawned >= tank_care_pellets()) {
            break;
        }
    }
}

void tank_frame(float dt, bool fresh_background) {
    if (s_air_req.exchange(0) != 0) {
        tank_care_start_air();
    }
    if (s_feed_req.exchange(0) != 0) {
        tank_feed();
    }
    if (dt > 0.1f) {
        dt = 0.1f;
    }
    display_dirty_reset();
    if (fresh_background) {
        display_copy_bg(false);
        display_dirty_add(0, kScreenH);
        for (Fish& f : s_fish) {
            Invalidate(f);
        }
        for (Plant& p : s_plants) {
            Invalidate(p);
        }
        for (Mover& m : s_pellets) {
            Invalidate(m);
        }
        for (Mover& m : s_bubbles) {
            Invalidate(m);
        }
        Invalidate(s_jelly);
    } else {
        for (Fish& f : s_fish) {
            Restore(f);
        }
        for (Plant& p : s_plants) {
            Restore(p);
        }
        for (Mover& m : s_pellets) {
            Restore(m);
        }
        for (Mover& m : s_bubbles) {
            Restore(m);
        }
        Restore(s_jelly);
    }

    for (Plant& p : s_plants) {
        const float sway = std::strcmp(tank_care_climate(), "cold") == 0 ? 0.6f : 1.0f;
        p.phase += dt * p.speed * sway;
        if (p.phase >= 256.0f) {
            p.phase -= 256.0f;
        }
    }
    ConsiderEnter(dt);
    for (Fish& f : s_fish) {
        UpdateFish(f, dt);
    }
    UpdateJelly(dt);

    for (Mover& p : s_pellets) {
        if (!p.on) {
            continue;
        }
        p.y += p.vy * dt;
        if (p.y > kScreenH + 8.0f) {
            p.on = false;
        }
    }
    s_bubble_timer -= dt;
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
    for (Mover& b : s_bubbles) {
        if (!b.on) {
            continue;
        }
        b.y -= b.vy * dt;
        b.x += sinf(b.y * 0.08f) * 8.0f * dt;
        if (b.y < -12.0f) {
            b.on = false;
        }
    }

    DrawAll();
    display_flush_dirty();

    s_frames += 1;
    s_fps_acc += dt;
    if (s_fps_acc >= 5.0f) {
        ESP_LOGI("tank", "%.1f fps, free %u", s_frames / s_fps_acc,
                 static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
        s_frames = 0;
        s_fps_acc = 0;
    }
}
