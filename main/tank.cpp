#include "tank.hpp"

#include "assets.hpp"
#include "blit.hpp"
#include "display.hpp"

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>

#include <cmath>

namespace {

constexpr int kFishCount = 3;
constexpr int kPelletCount = 6;
constexpr int kBubbleCount = 8;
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

Fish s_fish[kFishCount];
Mover s_pellets[kPelletCount];
Mover s_bubbles[kBubbleCount];
Plant s_plants[kPlantCount];
int s_next_kind = 0;
float s_enter_in = 0.4f;
float s_bubble_timer = 0.4f;
int s_frames = 0;
float s_fps_acc = 0;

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

void SpawnBubble(float x, float y) {
    for (Mover& b : s_bubbles) {
        if (b.on) {
            continue;
        }
        b.on = true;
        b.x = x;
        b.y = y;
        b.vy = Randf(18.0f, 32.0f);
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
        if (d < 22.0f && d > 0.5f) {
            f.x += dx / d * 22.0f * dt;
            f.y += dy / d * 22.0f * dt;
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
    f.small = true;
    f.kind = s_next_kind % 4;
    s_next_kind += 1;
    f.facing_right = (esp_random() & 1) != 0;
    f.y = Randf(48.0f, 196.0f);
    f.x = f.facing_right ? -24.0f : static_cast<float>(kScreenW + 24);
    f.pitch = Randf(-0.2f, 0.2f);
    f.pitch_target = f.pitch;
    f.pitch_wander = Randf(1.2f, 2.4f);
    f.turning = false;
    f.turn_flipped = false;
    f.turn = 0;
    f.leaving = false;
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

    const bool hungry = !f.leaving && SeekFood(f);
    if (!f.turning) {
        if (hungry) {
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
            if (f.y < 30.0f) {
                f.pitch_target = Randf(0.16f, 0.36f);
            } else if (f.y > kScreenH - 30.0f) {
                f.pitch_target = Randf(-0.36f, -0.16f);
            }
            const bool hit_side =
                (f.facing_right && f.x > kScreenW - 28.0f) || (!f.facing_right && f.x < 28.0f);
            if (hit_side) {
                f.turning = true;
                f.turn = 0;
                f.turn_flipped = false;
            }
        }
    }

    float speed = 28.0f;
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
        if (f.y < 16.0f) {
            f.y = 16.0f;
            f.pitch_target = fabsf(f.pitch_target);
        } else if (f.y > kScreenH - 16.0f) {
            f.y = static_cast<float>(kScreenH - 16);
            f.pitch_target = -fabsf(f.pitch_target);
        }
    }
    if (f.leaving && (f.x < -36.0f || f.x > kScreenW + 36.0f)) {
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
            if (ex * ex + ey * ey < 14.0f * 14.0f) {
                p.on = false;
                SpawnBubble(f.x, f.y);
            }
        }
    }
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
    const float bob = sinf(f.bob) * 1.2f;
    const int dx = static_cast<int>(f.x) - dw / 2;
    const int dy = static_cast<int>(f.y + bob) - sp->h / 2;
    int pitch = static_cast<int>(f.pitch * 8.0f);
    if (pitch > 3) {
        pitch = 3;
    }
    if (pitch < -3) {
        pitch = -3;
    }
    f.prev = blit_fish(sp, dx, dy, f.facing_right, f.phase, 5, squash_q8, pitch);
}

void DrawAll() {
    for (Plant& p : s_plants) {
        const Sprite* sp = assets_sprite(p.id);
        p.prev = blit_shear(sp, p.x, p.y, static_cast<int>(p.phase) & 255, p.amp);
    }
    for (Fish& f : s_fish) {
        DrawFish(f);
    }
    for (Mover& b : s_bubbles) {
        if (!b.on) {
            b.prev.valid = false;
            continue;
        }
        const Sprite* sp = assets_sprite(kSpBubble);
        b.prev = blit_image(sp, static_cast<int>(b.x) - 8, static_cast<int>(b.y) - 8);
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
        if (++spawned >= 4) {
            break;
        }
    }
}

void tank_frame(float dt, bool fresh_background) {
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
    }

    for (Plant& p : s_plants) {
        p.phase += dt * p.speed;
        if (p.phase >= 256.0f) {
            p.phase -= 256.0f;
        }
    }
    ConsiderEnter(dt);
    for (Fish& f : s_fish) {
        UpdateFish(f, dt);
    }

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
        s_bubble_timer = Randf(0.7f, 1.6f);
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
