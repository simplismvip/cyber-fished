#include "tank.hpp"

#include "assets.hpp"
#include "blit.hpp"
#include "display.hpp"
#include "tank_care.hpp"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <nvs.h>

#include <atomic>
#include <cmath>
#include <cstring>

namespace {

constexpr int kFishMax = 5;
constexpr int kFishStart = 3;
// 小鱼图再放大 1.3 倍。256 是原图，333 约等于 1.3。
constexpr int kFishScaleQ8 = 333;
// 水母图是 26×34，按原尺寸绘制。
constexpr int kJellyScale = 1;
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
    bool dropping = false;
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

Fish s_fish[kFishMax];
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
std::atomic<uint8_t> s_add_req{0};
std::atomic<uint8_t> s_cast_req{0};
std::atomic<uint8_t> s_reel_req{0};
std::atomic<int> s_want{kFishStart};
std::atomic<int> s_play{0};
std::atomic<int> s_bite_kind{-1};
bool s_drop_next = false;
constexpr float kHookRest = 168.0f;

enum Play { kIdle = 0, kDrop, kWait, kBite, kLift, kCaught, kMiss, kEarly, kEmpty, kSlip };

Actor s_hook_prev;
bool s_hook_on = false;
float s_hook_x = 120;
float s_hook_y = 8;
float s_hook_vy = 0;
float s_hook_bob = 0;
float s_play_t = 0;
int s_bite_i = -1;
float s_bite_cool = 0;

float Randf(float a, float b) {
    return a + (static_cast<float>(esp_random()) / 4294967295.0f) * (b - a);
}

int SpriteFor(const Fish& f) {
    if (f.kind == 4) {
        return kSpShark;
    }
    return f.kind * 2 + (f.small ? 1 : 0);
}

int FishScaleQ8(const Fish& f) {
    // 鲨鱼只有大图，缩小到和其他鱼接近。
    return f.kind == 4 ? 128 : kFishScaleQ8;
}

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

int PickKind() {
    bool used[5] = {};
    for (const Fish& o : s_fish) {
        if (o.on && o.kind >= 0 && o.kind < 5) {
            used[o.kind] = true;
        }
    }
    for (int k = 0; k < 5; ++k) {
        if (!used[k]) {
            return k;
        }
    }
    return s_next_kind % 5;
}

void EnterFish(Fish& f) {
    f.on = true;
    f.small = true;
    f.kind = PickKind();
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
    f.dropping = false;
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
    if (s_enter_in > 0 || ActiveCount() >= s_want.load()) {
        return;
    }
    for (Fish& f : s_fish) {
        if (f.on) {
            continue;
        }
        EnterFish(f);
        if (s_drop_next && ActiveCount() == s_want.load()) {
            f.dropping = true;
            f.x = 120.0f;
            f.y = -28.0f;
            f.facing_right = true;
            f.pitch = 0.55f;
            f.pitch_target = 0.55f;
            s_drop_next = false;
        }
        s_enter_in = Randf(1.7f, 2.6f);
        return;
    }
}

const char* KindName(int kind) {
    switch (kind) {
        case 0:
            return "小丑鱼";
        case 1:
            return "蓝鱼";
        case 2:
            return "黄鱼";
        case 4:
            return "鲨鱼";
        default:
            return "灯鱼";
    }
}

void SaveWant() {
    nvs_handle_t handle = 0;
    if (nvs_open("tank", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    nvs_set_u8(handle, "fish_n", static_cast<uint8_t>(s_want.load()));
    nvs_commit(handle);
    nvs_close(handle);
}

void LoadWant() {
    nvs_handle_t handle = 0;
    uint8_t n = kFishStart;
    if (nvs_open("tank", NVS_READONLY, &handle) == ESP_OK) {
        if (nvs_get_u8(handle, "fish_n", &n) != ESP_OK) {
            n = kFishStart;
        }
        nvs_close(handle);
    }
    if (n > kFishMax) {
        n = kFishMax;
    }
    s_want.store(n);
}

void SetPlay(int play) {
    s_play.store(play);
    s_play_t = 0;
}

void EndHook(int play) {
    s_bite_i = -1;
    s_bite_kind.store(-1);
    s_hook_on = play != kIdle;
    SetPlay(play);
}

bool Hooked(const Fish& f) { return s_bite_i >= 0 && &f == &s_fish[s_bite_i]; }

bool HookCurious(const Fish& f) {
    const Fish* best = nullptr;
    float best_d = 110.0f;
    for (const Fish& o : s_fish) {
        if (!o.on || o.leaving) {
            continue;
        }
        const float dx = o.x - s_hook_x;
        const float dy = o.y - s_hook_y;
        const float d = sqrtf(dx * dx + dy * dy);
        if (d < best_d) {
            best_d = d;
            best = &o;
        }
    }
    return best == &f;
}

void TryBite(float dt) {
    if (s_play.load() != kWait || tank_care_scared()) {
        return;
    }
    s_bite_cool -= dt;
    if (s_bite_cool > 0) {
        return;
    }
    int best = -1;
    float best_d = 42.0f;
    for (int i = 0; i < kFishMax; ++i) {
        const Fish& f = s_fish[i];
        if (!f.on || f.leaving) {
            continue;
        }
        const float dx = f.x - s_hook_x;
        const float dy = f.y - s_hook_y;
        const float d = sqrtf(dx * dx + dy * dy);
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    if (best < 0) {
        return;
    }
    const float rate = tank_care_hungry() ? 0.55f : 0.26f;
    const float roll = static_cast<float>(esp_random()) / 4294967295.0f;
    if (roll > rate * dt) {
        return;
    }
    s_bite_i = best;
    s_bite_kind.store(s_fish[best].kind);
    s_fish[best].leaving = false;
    SetPlay(kBite);
}

void FinishCatch() {
    if (s_bite_i >= 0) {
        s_fish[s_bite_i].on = false;
        s_fish[s_bite_i].prev.valid = false;
        s_bite_i = -1;
    }
    s_bite_kind.store(-1);
    int want = s_want.load();
    if (want > 0) {
        s_want.store(want - 1);
        SaveWant();
        tank_care_set_fish(s_want.load());
    }
    s_hook_on = false;
    SetPlay(kCaught);
}

void UpdatePlay(float dt) {
    if (s_add_req.exchange(0) != 0 && s_play.load() == kIdle && s_want.load() < kFishMax) {
        s_want.store(s_want.load() + 1);
        SaveWant();
        tank_care_set_fish(s_want.load());
        s_drop_next = true;
        s_enter_in = 0.15f;
    }
    if (s_cast_req.exchange(0) != 0 && s_play.load() == kIdle && s_want.load() > 0) {
        s_hook_on = true;
        s_hook_x = 120;
        s_hook_y = 6;
        s_hook_vy = 10;
        s_hook_bob = 0;
        s_bite_i = -1;
        s_bite_kind.store(-1);
        s_bite_cool = 0.4f;
        SetPlay(kDrop);
    }
    if (s_reel_req.exchange(0) != 0) {
        const int play = s_play.load();
        if (play == kDrop || play == kWait) {
            EndHook(kEarly);
        } else if (play == kBite) {
            float chance = 0.28f;
            if (s_play_t >= 0.40f && s_play_t <= 1.8f) {
                chance = 0.60f;
            }
            const float roll = static_cast<float>(esp_random()) / 4294967295.0f;
            if (roll < chance) {
                SetPlay(kLift);
            } else {
                if (s_bite_i >= 0) {
                    s_fish[s_bite_i].leaving = true;
                    s_fish[s_bite_i].tx = s_fish[s_bite_i].x < 120 ? -80.0f : 320.0f;
                }
                EndHook(kSlip);
            }
        }
    }

    const int play = s_play.load();
    s_play_t += dt;
    s_hook_bob += dt;
    if (play == kDrop) {
        s_hook_vy += 48.0f * dt;
        if (s_hook_vy > 78.0f) {
            s_hook_vy = 78.0f;
        }
        if (s_hook_y > kHookRest - 28.0f && s_hook_vy > 22.0f) {
            s_hook_vy *= 0.90f;
        }
        s_hook_y += s_hook_vy * dt;
        if (s_hook_y >= kHookRest) {
            s_hook_y = kHookRest;
            s_hook_vy = 0;
            SetPlay(kWait);
        }
    } else if (play == kWait) {
        s_hook_y = kHookRest + sinf(s_hook_bob * 2.2f) * 4.0f;
        TryBite(dt);
    } else if (play == kBite) {
        s_hook_y = kHookRest + sinf(s_hook_bob * 7.0f) * 6.0f;
        if (tank_care_scared() || s_play_t > 3.0f) {
            s_bite_i = -1;
            s_bite_kind.store(-1);
            s_bite_cool = 1.6f;
            SetPlay(kWait);
        }
    } else if (play == kLift) {
        const float u = s_hook_y / kHookRest;
        const float speed = 180.0f + 320.0f * (u < 0.0f ? 0.0f : u);
        s_hook_y -= speed * dt;
        if (s_hook_y <= 8.0f) {
            FinishCatch();
        }
    } else if (play == kCaught || play == kMiss || play == kEarly || play == kEmpty || play == kSlip) {
        if (s_hook_on) {
            const float u = s_hook_y / kHookRest;
            const float speed = 180.0f + 320.0f * (u < 0.0f ? 0.0f : u);
            s_hook_y -= speed * dt;
            if (s_hook_y < 4.0f) {
                s_hook_on = false;
            }
        }
        if (s_play_t > 2.4f) {
            s_hook_on = false;
            SetPlay(kIdle);
        }
    }
}

void UpdateFish(Fish& f, float dt) {
    if (!f.on) {
        return;
    }
    if (Hooked(f)) {
        f.bob += dt * 4.0f;
        f.phase = (f.phase + static_cast<int>(dt * 720.0f)) & 255;
        f.x = s_hook_x + sinf(f.bob) * 5.0f;
        f.y = s_hook_y + 16.0f;
        f.pitch = 0.2f;
        return;
    }
    if (f.dropping) {
        f.bob += dt * 2.0f;
        f.phase = (f.phase + static_cast<int>(dt * 520.0f)) & 255;
        f.x = 120.0f + sinf(f.bob) * 3.0f;
        f.y += 46.0f * dt;
        f.pitch = 0.5f;
        if (f.y >= 78.0f) {
            f.dropping = false;
            f.y = 78.0f;
            f.pitch = 0;
            f.pitch_target = 0;
            f.tx = Randf(48.0f, 192.0f);
            f.ty = Randf(64.0f, 160.0f);
        }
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
        if (!f.scare_latched) {
            const bool flee_right = f.x >= static_cast<float>(kScreenW) * 0.5f;
            f.scare_tx = flee_right ? static_cast<float>(kScreenW + 80) : -80.0f;
            f.scare_latched = true;
        }
        f.tx = f.scare_tx;
        f.ty = f.y;
    } else if (s_play.load() == kWait && !f.leaving &&
               (tank_care_hungry() || HookCurious(f))) {
        f.tx = s_hook_x;
        f.ty = s_hook_y + 8.0f;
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
        if (hungry || scared || care_steer ||
            (s_play.load() == kWait && (tank_care_hungry() || HookCurious(f)))) {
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
            if (f.stay <= 0 && s_play.load() == kIdle) {
                f.leaving = true;
            }
        }
        if (!f.leaving && !scared && !f.turning) {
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

    float speed = scared ? 112.0f : 28.0f * tank_care_speed_scale();
    if (f.turning) {
        f.turn += dt / (scared ? 0.16f : 0.42f);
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
    if (!f.leaving && !scared && !f.dropping) {
        PushApart(f, dt);
        if (f.y < 32.0f) {
            f.y = 32.0f;
            f.pitch_target = fabsf(f.pitch_target);
        } else if (f.y > kScreenH - 32.0f) {
            f.y = static_cast<float>(kScreenH - 32);
            f.pitch_target = -fabsf(f.pitch_target);
        }
    }
    if ((f.leaving || scared) && (f.x < -72.0f || f.x > kScreenW + 72.0f)) {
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
    const int scale_q8 = FishScaleQ8(f);
    const float squash = 1.0f - 0.18f * sinf(f.turn * 3.1415926f);
    const int squash_q8 = static_cast<int>(squash * 256.0f);
    int dw = sp->w * scale_q8 / 256;
    dw = (dw * squash_q8) >> 8;
    const int dh = sp->h * scale_q8 / 256;
    const float bob = sinf(f.bob) * 2.4f;
    const int dx = static_cast<int>(f.x) - dw / 2;
    const int dy = static_cast<int>(f.y + bob) - dh / 2;
    int pitch = static_cast<int>(f.pitch * 8.0f);
    if (pitch > 6) {
        pitch = 6;
    }
    if (pitch < -6) {
        pitch = -6;
    }
    f.prev = blit_fish(sp, dx, dy, f.facing_right, f.phase, 13, squash_q8, pitch, scale_q8);
}

void Plot(int x, int y, uint16_t color) {
    if ((unsigned)x < kScreenW && (unsigned)y < kScreenH) {
        display_fb()[y * kScreenW + x] = color;
    }
}

void PlotThick(int x, int y, int rad, uint16_t color) {
    for (int dy = -rad; dy <= rad; ++dy) {
        for (int dx = -rad; dx <= rad; ++dx) {
            if (dx * dx + dy * dy <= rad * rad + 1) {
                Plot(x + dx, y + dy, color);
            }
        }
    }
}

void Stroke(int x0, int y0, int x1, int y1, int rad, uint16_t color) {
    int dx = x1 - x0;
    int dy = y1 - y0;
    int steps = dx < 0 ? -dx : dx;
    const int ady = dy < 0 ? -dy : dy;
    if (ady > steps) {
        steps = ady;
    }
    if (steps < 1) {
        steps = 1;
    }
    for (int i = 0; i <= steps; ++i) {
        PlotThick(x0 + dx * i / steps, y0 + dy * i / steps, rad, color);
    }
}

void DrawHook() {
    if (!s_hook_on) {
        s_hook_prev.prev.valid = false;
        return;
    }
    const uint16_t line = Rgb565(214, 196, 164);
    const uint16_t metal = Rgb565(243, 230, 207);
    const int hx = static_cast<int>(s_hook_x);
    const int hy = static_cast<int>(s_hook_y);
    for (int y = 0; y < hy; ++y) {
        Plot(hx, y, line);
        Plot(hx + 1, y, line);
    }
    // J 形鱼钩：鱼线接到直柄，底部向下弯，钩尖朝上。
    // 屏幕坐标 Y 向下，圆弧要用 cy - r*sin，弯才会朝下。
    Stroke(hx, hy, hx, hy + 16, 1, metal);
    int px = hx;
    int py = hy + 16;
    const int cx = hx + 7;
    const int cy = hy + 16;
    for (int a = 180; a <= 360; a += 10) {
        const float rad = static_cast<float>(a) * 3.1415926f / 180.0f;
        const int x = cx + static_cast<int>(7.0f * cosf(rad));
        const int y = cy - static_cast<int>(7.0f * sinf(rad));
        Stroke(px, py, x, y, 1, metal);
        px = x;
        py = y;
    }
    Stroke(px, py, hx + 14, hy + 9, 1, metal);
    Stroke(hx + 14, hy + 9, hx + 11, hy + 12, 1, metal);
    Rect r;
    r.x = hx - 4;
    r.y = 0;
    r.w = 24;
    r.h = hy + 30;
    r.valid = true;
    display_dirty_add(r.y, r.h);
    s_hook_prev.prev = r;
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
    DrawHook();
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
    LoadWant();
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
    tank_care_set_fish(s_want.load());
}

void tank_request_feed() { s_feed_req.store(1); }

void tank_request_air() { s_air_req.store(1); }

void tank_request_add() { s_add_req.store(1); }

void tank_request_cast() { s_cast_req.store(1); }

void tank_request_reel() { s_reel_req.store(1); }

int tank_fish_count() { return s_want.load(); }

int tank_fish_max() { return kFishMax; }

const char* tank_play_name() {
    switch (s_play.load()) {
        case kDrop:
            return "drop";
        case kWait:
            return "wait";
        case kBite:
            return "bite";
        case kLift:
            return "lift";
        case kCaught:
            return "caught";
        case kMiss:
            return "miss";
        case kEarly:
            return "early";
        case kEmpty:
            return "empty";
        case kSlip:
            return "slip";
        default:
            return "idle";
    }
}

const char* tank_bite_name() {
    const int kind = s_bite_kind.load();
    if (kind < 0) {
        return "";
    }
    return KindName(kind);
}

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
    UpdatePlay(dt);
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
        Invalidate(s_hook_prev);
    } else {
        for (Fish& f : s_fish) {
            Restore(f);
        }
        Restore(s_hook_prev);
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
