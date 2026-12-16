#include "mochi_scene.hpp"

#include "aht20.hpp"
#include "fx.hpp"
#include "mic.hpp"

#include <esp_log.h>
#include <esp_timer.h>

#include <cstring>

namespace {

constexpr const char* kTag = "mochi";

constexpr uint16_t kInk = 0x2925;
constexpr uint16_t kEdge = 0x9B6C;
constexpr uint16_t kBody = 0xFFDF;
constexpr uint16_t kPink = 0xFD95;
constexpr uint16_t kHeartC = 0xF48F;
constexpr uint16_t kGreen = 0x76B2;
constexpr uint16_t kLeaf = 0xB7D9;
constexpr uint16_t kShadow = 0x2945;
constexpr uint16_t kWhite = 0xFFFF;
constexpr uint16_t kStar = 0xFE0C;
constexpr uint16_t kSweat = 0x8E9E;

// 阈值和动画时长放在这里，不写进具体的画图过程。回差避免在临界值上来回跳。
constexpr float kTempHot = 27.0f;
constexpr float kTempHotClear = 26.0f;
constexpr float kTempCold = 19.0f;
constexpr float kTempColdClear = 20.0f;
constexpr float kHumidHigh = 70.0f;
constexpr float kHumidHighClear = 65.0f;
constexpr float kHumidLow = 35.0f;
constexpr float kHumidLowClear = 40.0f;
constexpr int kBeatQuiet = 22;
constexpr int kBeatTalk = 48;
constexpr int kBeatLoud = 150;
constexpr int kBeatOnset = 35;
constexpr int kTalkMs = 1600;
constexpr int kQuietSleepMs = 12000;
constexpr int kMicArmMs = 400;

enum class Clip : uint8_t {
    Happy,
    Sway,
    Curious,
    Sprout,
    Shy,
    Heart,
    Hop,
    Yawn,
    Bounce,
    Daze,
    Nap,
    Sleep,
    Surprised,
    Loud,
    Hot,
    Cold,
    Humid,
    Dry,
};

constexpr Clip kIdle[] = {
    Clip::Happy, Clip::Sway,   Clip::Curious, Clip::Sprout, Clip::Shy,  Clip::Heart,
    Clip::Hop,   Clip::Yawn,   Clip::Bounce,  Clip::Daze,   Clip::Nap,  Clip::Sleep,
};

Clip s_clip = Clip::Bounce;
int s_ms = 0;
int s_dur = 4000;
int s_clock = 0;
bool s_interrupt = false;
bool s_sleep_hold = false;
bool s_skip = false;
bool s_hot = false;
bool s_cold = false;
bool s_wet = false;
bool s_dry = false;
int s_quiet_ms = 0;
int s_talk_ms = 0;
int s_refract = 0;
int s_mic_arm = 0;
int s_prev_beat = 0;
Rng s_rng{1};

int s_frames = 0;
int s_draw_sum = 0;
int s_draw_max = 0;
int64_t s_log_at = 0;

int Duration(Clip clip) {
    switch (clip) {
        case Clip::Bounce:
            return 4000;
        case Clip::Happy:
            return 2800;
        case Clip::Sway:
        case Clip::Nap:
            return 2200;
        case Clip::Yawn:
        case Clip::Curious:
        case Clip::Daze:
        case Clip::Sleep:
            return 2000;
        case Clip::Hop:
            return 1400;
        case Clip::Surprised:
            return 1200;
        case Clip::Loud:
            return 1000;
        default:
            return 1800;
    }
}

bool IsClimate(Clip clip) {
    return clip == Clip::Hot || clip == Clip::Cold || clip == Clip::Humid || clip == Clip::Dry;
}

void Begin(Clip clip, bool interrupt) {
    s_clip = clip;
    s_ms = 0;
    s_dur = Duration(clip);
    s_interrupt = interrupt;
    if (s_dur < 1) {
        s_dur = 1;
    }
}

void PickIdle() {
    Clip next = s_clip;
    for (int n = 0; n < 4; ++n) {
        next = kIdle[s_rng.Upto(static_cast<int>(sizeof(kIdle) / sizeof(kIdle[0])))];
        if (next != s_clip) {
            break;
        }
    }
    Begin(next, false);
}

const char* ClipName(Clip clip) {
    switch (clip) {
        case Clip::Happy:
            return "happy";
        case Clip::Sway:
            return "sway";
        case Clip::Curious:
            return "curious";
        case Clip::Sprout:
            return "sprout";
        case Clip::Shy:
            return "shy";
        case Clip::Heart:
            return "heart";
        case Clip::Hop:
            return "hop";
        case Clip::Yawn:
            return "yawn";
        case Clip::Bounce:
            return "bounce";
        case Clip::Daze:
            return "daze";
        case Clip::Nap:
            return "nap";
        case Clip::Sleep:
            return "sleep";
        case Clip::Surprised:
            return "surprised";
        case Clip::Loud:
            return "loud";
        case Clip::Hot:
            return "hot";
        case Clip::Cold:
            return "cold";
        case Clip::Humid:
            return "humid";
        case Clip::Dry:
            return "dry";
    }
    return "?";
}

void UpdateClimate() {
    if (!aht20_ready()) {
        s_hot = false;
        s_cold = false;
        s_wet = false;
        s_dry = false;
        return;
    }
    const float temp = aht20_temp_c();
    const float humid = aht20_humidity();
    if (!s_hot && temp >= kTempHot) {
        s_hot = true;
    }
    if (s_hot && temp <= kTempHotClear) {
        s_hot = false;
    }
    if (!s_cold && temp <= kTempCold) {
        s_cold = true;
    }
    if (s_cold && temp >= kTempColdClear) {
        s_cold = false;
    }
    if (s_hot) {
        s_cold = false;
    }
    if (!s_wet && humid >= kHumidHigh) {
        s_wet = true;
    }
    if (s_wet && humid <= kHumidHighClear) {
        s_wet = false;
    }
    if (!s_dry && humid <= kHumidLow) {
        s_dry = true;
    }
    if (s_dry && humid >= kHumidLowClear) {
        s_dry = false;
    }
    if (s_wet) {
        s_dry = false;
    }
}

Clip ClimateClip() {
    if (s_hot) {
        return Clip::Hot;
    }
    if (s_cold) {
        return Clip::Cold;
    }
    if (s_wet) {
        return Clip::Humid;
    }
    if (s_dry) {
        return Clip::Dry;
    }
    return Clip::Happy;
}

bool ClimateActive() {
    return s_hot || s_cold || s_wet || s_dry;
}

void UpdateMic(int dt) {
    if (s_refract > 0) {
        s_refract -= dt;
    }
    if (!mic_live()) {
        s_sleep_hold = false;
        s_quiet_ms = 0;
        s_talk_ms = 0;
        s_prev_beat = 0;
        return;
    }
    const int beat = mic_beat();
    if (s_mic_arm > 0) {
        s_mic_arm -= dt;
        s_prev_beat = beat;
        return;
    }
    if (s_sleep_hold && beat >= kBeatTalk && s_clip != Clip::Surprised && s_clip != Clip::Loud) {
        s_sleep_hold = false;
        s_quiet_ms = 0;
        s_refract = 2000;
        Begin(Clip::Surprised, true);
    } else if (beat >= kBeatLoud && s_refract <= 0 && s_clip != Clip::Loud) {
        s_sleep_hold = false;
        s_refract = 2500;
        Begin(Clip::Loud, true);
    } else if (beat >= s_prev_beat + kBeatOnset && s_prev_beat < kBeatQuiet + 20 && s_refract <= 0 &&
               s_clip != Clip::Surprised) {
        s_sleep_hold = false;
        s_refract = 2000;
        Begin(Clip::Surprised, true);
    } else if (beat >= kBeatTalk) {
        s_talk_ms += dt;
        if (s_talk_ms >= kTalkMs && s_refract <= 0 && s_clip != Clip::Curious) {
            s_sleep_hold = false;
            s_talk_ms = 0;
            s_refract = 3000;
            Begin(Clip::Curious, true);
        }
    } else {
        s_talk_ms = 0;
    }
    if (beat <= kBeatQuiet) {
        s_quiet_ms += dt;
        if (s_quiet_ms >= kQuietSleepMs && !s_sleep_hold && !ClimateActive() && !s_interrupt) {
            s_sleep_hold = true;
            Begin(Clip::Sleep, false);
        }
    } else {
        s_quiet_ms = 0;
    }
    s_prev_beat = beat;
}

void Advance(int dt) {
    s_ms += dt;
    if (s_interrupt) {
        if (s_ms < s_dur) {
            return;
        }
        s_interrupt = false;
    }
    if (ClimateActive()) {
        const Clip mood = ClimateClip();
        if (s_clip != mood) {
            Begin(mood, false);
        } else if (s_ms >= s_dur) {
            s_ms = 0;
        }
        return;
    }
    if (IsClimate(s_clip)) {
        PickIdle();
        return;
    }
    if (s_sleep_hold) {
        if (s_clip != Clip::Sleep) {
            Begin(Clip::Sleep, false);
        } else if (s_ms >= s_dur) {
            s_ms = 0;
        }
        return;
    }
    if (s_skip || s_ms >= s_dur) {
        s_skip = false;
        PickIdle();
    }
}

struct Pose {
    int cx;
    int cy;
    int rx;
    int ry;
    int blush;
    int sprout;
    int gaze_x;
    int gaze_y;
    int yawn;
    int eye;
    int shadow;
};

Pose MakePose() {
    const int clock = s_clock;
    int sway = Sin256(clock / 18) * 2 / 127;
    int body_y = Sin256(clock / 16) / 80;
    int sprout = Sin256(clock / 12) * 3 / 127;
    int narrow = 100;
    int flat = 100;
    int blush = 100;
    int gaze_x = 0;
    int gaze_y = 0;
    int yawn = 0;
    int eye = 100;
    int shadow = 56;
    const int raw_u = s_dur > 0 ? s_ms * 256 / s_dur : 0;
    const int u = raw_u > 255 ? 255 : raw_u;

    switch (s_clip) {
        case Clip::Happy:
            break;
        case Clip::Sway:
            sway = Sin256(s_ms / 3) * 12 / 127;
            break;
        case Clip::Curious:
            gaze_x = Sin256(s_ms / 4) * 5 / 127;
            gaze_y = -7;
            sway = gaze_x;
            break;
        case Clip::Sprout:
            sprout = Sin256(s_ms / 2) * 8 / 127;
            gaze_y = -12;
            sway = 0;
            break;
        case Clip::Shy:
            blush = 165;
            gaze_x = -6;
            sway = Sin256(s_ms / 6) * 2 / 127;
            break;
        case Clip::Heart:
            break;
        case Clip::Hop:
            if (u < 70) {
                body_y = -18 * u / 70;
            } else if (u < 140) {
                body_y = -18 * (140 - u) / 70;
            }
            break;
        case Clip::Yawn:
            if (u < 90) {
                yawn = u * 100 / 90;
            } else if (u < 155) {
                yawn = 100;
            } else {
                yawn = 100 - (u - 155) * 100 / 100;
                if (yawn < 0) {
                    yawn = 0;
                }
            }
            break;
        case Clip::Bounce: {
            constexpr int kHop = 500;
            const int hu = s_ms % kHop;
            const int dir = ((s_ms / kHop) & 1) != 0 ? -1 : 1;
            const int lift = Sin256(hu * 128 / kHop) * 22 / 127;
            sway = dir * 24 * (hu * 2 - kHop) / kHop;
            body_y = -lift;
            sprout = lift / 5;
            blush = 120;
            if (hu < 70) {
                const int k = 70 - hu;
                flat = 100 + 32 * k / 70;
                narrow = 100 + 10 * k / 70;
                body_y += 5 * k / 70;
            } else if (hu > 430) {
                const int k = hu - 430;
                flat = 100 + 32 * k / 70;
                narrow = 100 + 10 * k / 70;
                body_y += 6 * k / 70;
            } else {
                flat = 90;
                narrow = 96;
            }
            shadow = 34 + 24 * (22 - lift) / 22;
            break;
        }
        case Clip::Daze:
            eye = 50;
            sway = Sin256(s_ms / 10) / 100;
            break;
        case Clip::Nap: {
            const int k = u < 115 ? u * 100 / 115 : 100;
            flat = 100 + 55 * k / 100;
            body_y += 30 * k / 100;
            eye = 30;
            sway /= 4;
            break;
        }
        case Clip::Sleep:
            sway /= 5;
            body_y /= 3;
            eye = 0;
            break;
        case Clip::Surprised:
            gaze_y = -4;
            if (u < 80) {
                body_y = -10 * (80 - u) / 80;
            }
            break;
        case Clip::Loud:
            if (u < 56) {
                body_y = -24 * u / 56;
            } else if (u < 128) {
                body_y = -24 * (128 - u) / 72;
            }
            break;
        case Clip::Hot:
            sway = Sin256(s_ms / 2) * 8 / 127;
            eye = 70;
            break;
        case Clip::Cold:
            narrow = 74;
            sway = Sin256(s_ms) * 3 / 127;
            eye = 72;
            break;
        case Clip::Humid:
            eye = 42;
            sway = Sin256(s_ms / 8) * 2 / 127;
            break;
        case Clip::Dry:
            break;
    }

    if (flat < 70) {
        flat = 70;
    }
    if (narrow < 60) {
        narrow = 60;
    }
    Pose pose;
    pose.cx = 120 + sway;
    pose.cy = 128 + body_y;
    pose.rx = 86 * narrow / 100;
    pose.ry = 73 * 100 / flat;
    pose.blush = blush;
    pose.sprout = sprout;
    pose.gaze_x = gaze_x;
    pose.gaze_y = gaze_y;
    pose.yawn = yawn;
    pose.eye = eye;
    pose.shadow = shadow;
    if (pose.rx < 8) {
        pose.rx = 8;
    }
    if (pose.ry < 8) {
        pose.ry = 8;
    }
    return pose;
}

void HappyEye(int x, int y) {
    FillEll(x, y, 16, 10, kInk, 0);
    FillEll(x, y + 6, 18, 8, kBody, 0);
}

void ShutEye(int x, int y) {
    FillEll(x, y, 16, 8, kInk, 0);
    FillEll(x, y + 5, 18, 6, kBody, 0);
}

void ThickSeg(int x0, int y0, int x1, int y1) {
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            Line(x0 + dx, y0 + dy, x1 + dx, y1 + dy, kInk);
        }
    }
}

void QuadArc(int ax, int ay, int bx, int by, int cx, int cy) {
    int px = ax;
    int py = ay;
    for (int i = 1; i <= 10; ++i) {
        const int u = 10 - i;
        const int x = (u * u * ax + 2 * u * i * bx + i * i * cx) / 100;
        const int y = (u * u * ay + 2 * u * i * by + i * i * cy) / 100;
        ThickSeg(px, py, x, y);
        px = x;
        py = y;
    }
}

void WMouth(int mx, int my, int scale) {
    const int half = 13 * scale / 100;
    const int mid = 13 * scale / 200;
    const int dip = 9 * scale / 100;
    const int join = scale / 100;
    QuadArc(mx - half, my, mx - mid, my + dip, mx, my + join);
    QuadArc(mx, my + join, mx + mid, my + dip, mx + half, my);
}

void OpenEye(int x, int y, int rx, int ry, int hlx, int hly) {
    if (ry < 2) {
        ry = 2;
    }
    FillEll(x, y, rx, ry, kInk, 0);
    if (ry >= 8) {
        FillEll(x + hlx, y + hly, 4, 4, kWhite, 0);
    } else if (ry >= 5) {
        FillEll(x + hlx, y + hly, 3, 3, kWhite, 0);
    }
}

void Plus(int x, int y, int r, uint16_t color) {
    Line(x - r, y, x + r, y, color);
    Line(x - r, y + 1, x + r, y + 1, color);
    Line(x, y - r, x, y + r, color);
    Line(x + 1, y - r, x + 1, y + r, color);
}

void Heart(int x, int y, int s) {
    if (s < 3) {
        s = 3;
    }
    FillEll(x - s / 2, y, s / 2 + 1, s / 2 + 1, kHeartC, 0);
    FillEll(x + s / 2, y, s / 2 + 1, s / 2 + 1, kHeartC, 0);
    FillEll(x, y + s / 2, s, s / 2 + 1, kHeartC, 0);
}

void Drop(int x, int y, int s) {
    FillEll(x, y, 3 * s / 2, 5 * s / 2, kSweat, 0);
    FillEll(x - 1, y - 2, 1, 2, kWhite, 0);
    Line(x, y + 4 * s / 2, x, y + 7 * s / 2, kSweat);
}

void Zee(int x, int y, int s) {
    Line(x - s, y - s, x + s, y - s, kWhite);
    Line(x - s, y - s + 1, x + s, y - s + 1, kWhite);
    Line(x + s, y - s, x - s, y + s, kWhite);
    Line(x + s - 1, y - s, x - s - 1, y + s, kWhite);
    Line(x - s, y + s, x + s, y + s, kWhite);
    Line(x - s, y + s + 1, x + s, y + s + 1, kWhite);
}

void Draw(const Pose& pose) {
    const int cx = pose.cx;
    const int cy = pose.cy;
    FillEll(pose.cx, 214, pose.shadow, 7, kShadow, 0);
    FillEll(cx, cy, pose.rx + 2, pose.ry + 2, kEdge, 0);
    FillEll(cx, cy, pose.rx, pose.ry, kBody, 0);
    FillEll(cx - 26, cy - 28, 14, 9, kWhite, 0);

    const int top = cy - pose.ry;
    const int sy = top - 18 + pose.sprout;
    Line(cx - 1, top - 1, cx - 1, sy + 6, kGreen);
    Line(cx, top - 1, cx, sy + 6, kGreen);
    Line(cx + 1, top - 1, cx + 1, sy + 6, kGreen);
    FillEll(cx - 16, sy + 2, 18, 9, kEdge, 0);
    FillEll(cx - 16, sy + 2, 15, 7, kLeaf, 0);
    FillEll(cx + 15, sy - 1, 17, 8, kEdge, 0);
    FillEll(cx + 15, sy - 1, 14, 6, kLeaf, 0);

    const int brx = 12 * pose.blush / 100;
    const int bry = 7 * pose.blush / 100;
    FillEll(cx - 38, cy + 16, brx, bry, kPink, 0);
    FillEll(cx - 42, cy + 14, 3, 2, kWhite, 0);
    FillEll(cx + 38, cy + 16, brx, bry, kPink, 0);
    FillEll(cx + 34, cy + 14, 3, 2, kWhite, 0);

    int eh = pose.eye * 14 / 100;
    if (eh < 5) {
        eh = 5;
    }
    switch (s_clip) {
        case Clip::Happy:
        case Clip::Heart:
        case Clip::Bounce:
            HappyEye(cx - 28, cy - 8);
            HappyEye(cx + 28, cy - 8);
            WMouth(cx, cy + 20, 150);
            break;
        case Clip::Yawn:
            if (pose.yawn > 45) {
                ShutEye(cx - 28, cy - 8);
                ShutEye(cx + 28, cy - 8);
            } else {
                HappyEye(cx - 28, cy - 6);
                HappyEye(cx + 28, cy - 6);
            }
            {
                const int mry = 6 + 16 * pose.yawn / 100;
                const int mrx = 12 - 2 * pose.yawn / 100;
                FillEll(cx, cy + 22, mrx, mry, kInk, 0);
                if (mry > 6) {
                    FillEll(cx, cy + 20, mrx - 3, mry - 4, kBody, 0);
                }
            }
            break;
        case Clip::Sleep:
            ShutEye(cx - 28, cy - 8);
            ShutEye(cx + 28, cy - 8);
            WMouth(cx, cy + 20, 100);
            break;
        case Clip::Shy:
            OpenEye(cx - 24 + pose.gaze_x, cy - 8, 11, 13, -4, -3);
            OpenEye(cx + 20 + pose.gaze_x, cy - 8, 11, 13, -4, -3);
            WMouth(cx - 2, cy + 22, 110);
            break;
        case Clip::Surprised:
        case Clip::Loud:
            OpenEye(cx - 28, cy - 10 + pose.gaze_y, 14, 17, -4, -4);
            OpenEye(cx + 28, cy - 10 + pose.gaze_y, 14, 17, -4, -4);
            FillEll(cx, cy + 24, 10, 11, kInk, 0);
            FillEll(cx, cy + 24, 6, 7, kBody, 0);
            break;
        case Clip::Curious:
        case Clip::Sprout:
            OpenEye(cx - 28 + pose.gaze_x, cy - 10 + pose.gaze_y, 12, 15, -3, -5);
            OpenEye(cx + 28 + pose.gaze_x, cy - 10 + pose.gaze_y, 12, 15, -3, -5);
            if (s_clip == Clip::Curious) {
                FillEll(cx, cy + 22, 7, 8, kInk, 0);
                FillEll(cx, cy + 22, 4, 5, kBody, 0);
            } else {
                WMouth(cx, cy + 20, 115);
            }
            break;
        case Clip::Dry:
            OpenEye(cx - 28, cy - 10, 12, 15, -4, -4);
            OpenEye(cx + 28, cy - 10, 12, 15, -4, -4);
            Line(cx - 16, cy + 18, cx - 6, cy + 26, kInk);
            Line(cx - 6, cy + 26, cx + 4, cy + 16, kInk);
            Line(cx + 4, cy + 16, cx + 16, cy + 26, kInk);
            Line(cx - 16, cy + 20, cx - 6, cy + 28, kInk);
            Line(cx - 6, cy + 28, cx + 4, cy + 18, kInk);
            Line(cx + 4, cy + 18, cx + 16, cy + 28, kInk);
            break;
        case Clip::Cold:
            OpenEye(cx - 28, cy - 6, 11, eh, -3, -2);
            OpenEye(cx + 28, cy - 6, 11, eh, -3, -2);
            WMouth(cx, cy + 20, 95);
            break;
        default:
            OpenEye(cx - 28, cy - 10, 12, eh, -4, -4);
            OpenEye(cx + 28, cy - 10, 12, eh, -4, -4);
            WMouth(cx, cy + 20, 130);
            break;
    }

    if (s_clip == Clip::Happy || s_clip == Clip::Bounce) {
        constexpr int kStarX[] = {28, 208, 170, 46};
        constexpr int kStarY[] = {64, 56, 30, 38};
        constexpr int kStarDelay[] = {0, 160, 310, 80};
        for (int i = 0; i < 4; ++i) {
            const int phase = (s_clock + kStarDelay[i]) % 480;
            if (phase >= 260) {
                continue;
            }
            const int r = 2 + (phase < 130 ? phase / 45 : (260 - phase) / 45);
            Plus(kStarX[i], kStarY[i], r, kStar);
        }
    } else if (s_clip == Clip::Heart) {
        const int raw_u = s_dur > 0 ? s_ms * 256 / s_dur : 0;
        const int u = raw_u > 255 ? 255 : raw_u;
        const int grow = Sin256(u / 2);
        const int sz = 4 + grow * 7 / 127;
        Heart(cx - 58, cy - 10 - u * 46 / 256, sz < 3 ? 3 : sz);
    } else if (s_clip == Clip::Surprised || s_clip == Clip::Loud) {
        Drop(cx + 64, cy - 30, 2);
    } else if (s_clip == Clip::Hot) {
        const int shift = (s_clock / 30) % 14;
        for (int side = -1; side <= 1; side += 2) {
            for (int i = 0; i < 3; ++i) {
                const int x0 = cx + side * (74 + shift + i * 3);
                const int y0 = cy - 18 + i * 16;
                Line(x0, y0, x0 + side * 14, y0 - 4, kWhite);
            }
        }
        Drop(cx + 58, cy - 8, 2);
    } else if (s_clip == Clip::Humid) {
        for (int i = 0; i < 3; ++i) {
            const int fall = (s_clock / 28 + i * 15) % 38;
            Drop(cx + 66 + i * 7, cy - 34 + fall, 1);
        }
    } else if (s_clip == Clip::Dry) {
        const int bob = Sin256(s_clock / 4) / 40;
        Drop(cx + 18, cy + 32 + bob, 1);
    } else if (s_clip == Clip::Sleep) {
        const int rise = (s_ms % 2000) * 14 / 2000;
        Zee(cx + 72, cy - 54 - rise, 6);
        Zee(cx + 90, cy - 72 - rise * 4 / 5, 8);
        Zee(cx + 106, cy - 90 - rise * 2 / 3, 10);
    }
}

}  // namespace

void mochi_next() {
    s_skip = true;
}

void mochi_frame(float dt_sec, bool entered) {
    if (entered) {
        s_clock = 0;
        s_interrupt = false;
        s_sleep_hold = false;
        s_skip = false;
        s_hot = false;
        s_cold = false;
        s_wet = false;
        s_dry = false;
        s_quiet_ms = 0;
        s_talk_ms = 0;
        s_refract = 0;
        s_mic_arm = kMicArmMs;
        s_prev_beat = 0;
        s_rng.s = static_cast<uint32_t>(esp_timer_get_time()) | 1u;
        s_frames = 0;
        s_draw_sum = 0;
        s_draw_max = 0;
        s_log_at = esp_timer_get_time();
        Begin(Clip::Bounce, false);
        mic_on_enter();
        ESP_LOGI(kTag, "enter");
    }

    mic_poll(dt_sec);

    int dt = static_cast<int>(dt_sec * 1000.0f);
    if (dt < 1) {
        dt = 1;
    } else if (dt > 80) {
        dt = 80;
    }
    s_clock += dt;
    UpdateClimate();
    UpdateMic(dt);
    Advance(dt);

    const int64_t t0 = esp_timer_get_time();
    std::memset(display_fb(), 0, kScreenW * kScreenH * sizeof(uint16_t));
    Draw(MakePose());
    display_flush_full();
    const int draw_ms = static_cast<int>((esp_timer_get_time() - t0) / 1000);
    ++s_frames;
    s_draw_sum += draw_ms;
    if (draw_ms > s_draw_max) {
        s_draw_max = draw_ms;
    }
    const int64_t now = esp_timer_get_time();
    if (now - s_log_at >= 2000000 && s_frames > 0) {
        const int avg = s_draw_sum / s_frames;
        ESP_LOGI(kTag, "draw avg %dms max %dms (draw-only up to %d fps), aht=%d mic=%d clip=%s",
                 avg, s_draw_max, avg > 0 ? 1000 / avg : 0, aht20_ready() ? 1 : 0, mic_live() ? 1 : 0,
                 ClipName(s_clip));
        s_frames = 0;
        s_draw_sum = 0;
        s_draw_max = 0;
        s_log_at = now;
    }
}
