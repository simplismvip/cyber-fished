#include "mochi_scene.hpp"

#include "aht20.hpp"
#include "fx.hpp"
#include "mic.hpp"
#include "mochi_pixel.hpp"
#include "mochi_tint.hpp"
#include "wifi_time.hpp"

#include <esp_log.h>
#include <esp_timer.h>
#include <nvs.h>

#include <atomic>
#include <cstring>
#include <ctime>

namespace {

constexpr const char* kTag = "mochi";

constexpr uint32_t kDefaultSkin = 0x00F7C4C1u;
constexpr uint16_t kPixInk = Rgb565(41, 36, 41);
constexpr uint16_t kPixLeaf = Rgb565(168, 214, 150);
constexpr uint16_t kPixLeafEdge = Rgb565(90, 150, 86);
constexpr uint16_t kPixShadow = Rgb565(48, 44, 52);
constexpr uint16_t kPixWhite = Rgb565(255, 255, 255);
constexpr uint16_t kPixHeart = Rgb565(232, 96, 112);
constexpr uint16_t kPixSweat = Rgb565(120, 176, 214);
constexpr int kPixScale = kMochiScale;
constexpr int kPixOrigin = kMochiOrigin;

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

constexpr uint8_t kActWake = 1;
constexpr uint8_t kActPoke = 2;
constexpr uint8_t kActHello = 3;
constexpr uint8_t kActNight = 4;
constexpr int64_t kCompanyUs = 12000000;

std::atomic<uint8_t> s_pet_act{0};
std::atomic<int64_t> s_pet_seen_us{0};
bool s_night = false;
bool s_company = false;
bool s_was_company = false;
bool s_hello_follow = false;
int s_poke_lock = 0;
int s_energy = 64;
int s_social = 80;
int s_bond = 0;
int s_energy_acc = 0;
int s_social_acc = 0;
int s_drowsy = 0;
int s_drowsy_phase = 0;
int s_greet_ms = 0;
bool s_sleep_noted = false;
bool s_nvs_ready = false;
std::atomic<uint32_t> s_skin{kDefaultSkin};
bool s_skin_loaded = false;
uint32_t s_skin_seen = 0xFFFFFFFFu;
uint16_t s_fill_c = Rgb565(247, 196, 193);
uint16_t s_outline_c = Rgb565(134, 108, 101);
uint16_t s_blush_c = Rgb565(232, 140, 138);
uint8_t s_hours[24] = {};

struct Pub {
    char line[96];
    uint8_t energy;
    uint8_t bond;
    uint8_t social;
    uint8_t company;
    uint8_t asleep;
};
Pub s_pub[2] = {};
std::atomic<uint8_t> s_pub_i{0};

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

int HourNow() {
    if (!time_valid()) {
        return -1;
    }
    const time_t now = time(nullptr);
    struct tm tm_now = {};
    localtime_r(&now, &tm_now);
    if (tm_now.tm_hour < 0 || tm_now.tm_hour > 23) {
        return -1;
    }
    return tm_now.tm_hour;
}

void PaintSkin(uint32_t ink) {
    const uint8_t r = static_cast<uint8_t>((ink >> 16) & 0xFF);
    const uint8_t g = static_cast<uint8_t>((ink >> 8) & 0xFF);
    const uint8_t b = static_cast<uint8_t>(ink & 0xFF);
    uint8_t outline_r = 0;
    uint8_t outline_g = 0;
    uint8_t outline_b = 0;
    uint8_t blush_r = 0;
    uint8_t blush_g = 0;
    uint8_t blush_b = 0;
    MochiOutline(r, g, b, &outline_r, &outline_g, &outline_b);
    MochiBlush(r, g, b, &blush_r, &blush_g, &blush_b);
    s_fill_c = Rgb565(r, g, b);
    s_outline_c = Rgb565(outline_r, outline_g, outline_b);
    s_blush_c = Rgb565(blush_r, blush_g, blush_b);
    s_skin_seen = ink;
}

void EnsureSkin() {
    if (!s_skin_loaded) {
        s_skin_loaded = true;
        nvs_handle_t handle = 0;
        if (nvs_open("mochi", NVS_READONLY, &handle) == ESP_OK) {
            uint32_t ink = kDefaultSkin;
            if (nvs_get_u32(handle, "skin", &ink) == ESP_OK) {
                s_skin.store(ink);
            }
            nvs_close(handle);
        }
    }
    const uint32_t ink = s_skin.load();
    if (ink != s_skin_seen) {
        PaintSkin(ink);
    }
}

void LoadPet() {
    EnsureSkin();
    if (s_nvs_ready) {
        return;
    }
    s_nvs_ready = true;
    nvs_handle_t handle = 0;
    if (nvs_open("mochi", NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    uint8_t bond = 0;
    if (nvs_get_u8(handle, "bond", &bond) == ESP_OK) {
        s_bond = bond;
    }
    size_t len = sizeof(s_hours);
    nvs_get_blob(handle, "hours", s_hours, &len);
    nvs_close(handle);
}

void SaveBond() {
    nvs_handle_t handle = 0;
    if (nvs_open("mochi", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_u8(handle, "bond", static_cast<uint8_t>(s_bond)) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

void AddBond(int n) {
    LoadPet();
    s_bond += n;
    if (s_bond > 100) {
        s_bond = 100;
    }
    if (s_bond < 0) {
        s_bond = 0;
    }
    SaveBond();
}

void NoteSleep() {
    if (s_sleep_noted) {
        return;
    }
    s_sleep_noted = true;
    const int hour = HourNow();
    if (hour < 0) {
        return;
    }
    if (s_hours[hour] < 20) {
        s_hours[hour]++;
    }
    nvs_handle_t handle = 0;
    if (nvs_open("mochi", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_blob(handle, "hours", s_hours, sizeof(s_hours)) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

void LeaveSleep() {
    s_sleep_hold = false;
    s_drowsy_phase = 0;
    s_drowsy = 0;
}

int TargetEnergy() {
    int target = 62;
    const int hour = HourNow();
    if (hour >= 7 && hour < 11) {
        target = 86;
    } else if (hour >= 11 && hour < 18) {
        target = 72;
    } else if (hour >= 18 && hour < 22) {
        target = 46;
    } else if (hour >= 0) {
        target = 24;
    }
    if (hour >= 0 && s_hours[hour] >= 4) {
        target -= 16;
    }
    if (s_company) {
        target += 14;
    }
    if (s_hot || s_wet) {
        target -= 14;
    }
    if (target < 8) {
        target = 8;
    }
    if (target > 100) {
        target = 100;
    }
    return target;
}

void LifePick() {
    Clip next = Clip::Sway;
    if (s_energy > 76) {
        constexpr Clip kHi[] = {Clip::Happy, Clip::Sway, Clip::Bounce, Clip::Hop, Clip::Sprout};
        next = kHi[s_rng.Upto(5)];
    } else if (s_company) {
        constexpr Clip kWith[] = {Clip::Sway, Clip::Curious, Clip::Daze, Clip::Happy, Clip::Heart};
        next = kWith[s_rng.Upto(5)];
    } else if (s_energy < 40) {
        constexpr Clip kLow[] = {Clip::Daze, Clip::Sway, Clip::Sprout, Clip::Yawn};
        next = kLow[s_rng.Upto(4)];
    } else {
        constexpr Clip kMid[] = {Clip::Sway, Clip::Curious, Clip::Daze, Clip::Happy, Clip::Sprout};
        next = kMid[s_rng.Upto(5)];
    }
    if (next == s_clip) {
        next = Clip::Sway;
    }
    Begin(next, false);
    if (next == Clip::Daze || next == Clip::Sway) {
        s_dur += s_dur;
    }
}

const char* SayLine() {
    if (s_poke_lock > 0) {
        return "被戳得不好意思了，想自己待一会儿。";
    }
    if (s_night) {
        return "已经睡了。你再打开这个页面，它会醒。";
    }
    if (s_sleep_hold || s_clip == Clip::Sleep) {
        const int hour = HourNow();
        if (hour >= 0 && s_hours[hour] >= 4) {
            return "这个点它常常会睡。";
        }
        return "它睡了，呼吸变得很轻。";
    }
    if (s_hot) {
        return "有点热，在给自己扇风。";
    }
    if (s_cold) {
        return "缩成一团，有点冷。";
    }
    if (s_wet) {
        return "空气潮潮的，它懒得动。";
    }
    if (s_dry) {
        return "嘴巴有点干。";
    }
    if (s_clip == Clip::Surprised || s_clip == Clip::Loud) {
        return "吓了一跳。";
    }
    if (s_clip == Clip::Hop || s_clip == Clip::Bounce) {
        return "嘿嘿。";
    }
    if (s_greet_ms > 0) {
        return "嗯，听见你了。";
    }
    if (s_drowsy_phase > 0 || s_clip == Clip::Yawn || s_clip == Clip::Nap) {
        return "眼皮有点沉。";
    }
    if (s_company && s_bond >= 30) {
        return "它记得你常来，就这么陪着。";
    }
    if (s_company) {
        return "你在的时候，它就安静地陪着。";
    }
    if (s_energy > 76) {
        return "今天精神不错，自己蹦了一下。";
    }
    if (s_energy < 36) {
        return "屋子里静静的。";
    }
    return "在发呆，偶尔晃晃触角。";
}

void Publish() {
    const uint8_t next = static_cast<uint8_t>(s_pub_i.load() ^ 1u);
    Pub& slot = s_pub[next];
    std::strncpy(slot.line, SayLine(), sizeof(slot.line) - 1);
    slot.line[sizeof(slot.line) - 1] = '\0';
    slot.energy = static_cast<uint8_t>(s_energy);
    slot.bond = static_cast<uint8_t>(s_bond);
    slot.social = static_cast<uint8_t>(s_social);
    slot.company = s_company ? 1 : 0;
    slot.asleep = (s_night || s_sleep_hold) ? 1 : 0;
    s_pub_i.store(next);
}

bool ClimateActive();

void Drift(int dt) {
    if (s_greet_ms > 0) {
        s_greet_ms -= dt;
        if (s_greet_ms < 0) {
            s_greet_ms = 0;
        }
    }
    s_energy_acc += dt;
    if (s_energy_acc >= 1600) {
        s_energy_acc = 0;
        const int target = TargetEnergy();
        if (s_energy < target) {
            s_energy++;
        } else if (s_energy > target) {
            s_energy--;
        }
        if (s_quiet_ms > 8000 && !s_company && s_energy > 8) {
            s_energy--;
        }
    }
    s_social_acc += dt;
    if (s_social_acc >= 8000 && s_poke_lock <= 0) {
        s_social_acc = 0;
        if (s_social < 100) {
            s_social += 8;
            if (s_social > 100) {
                s_social = 100;
            }
        }
    }
    const bool can_doze = !s_company && !s_night && !ClimateActive() && !s_interrupt && s_energy <= 28;
    if (can_doze) {
        s_drowsy += dt;
    } else if (s_drowsy_phase == 0) {
        s_drowsy = 0;
    }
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
        LeaveSleep();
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
        if (s_hello_follow) {
            s_hello_follow = false;
            Begin(Clip::Happy, false);
            return;
        }
    }
    if (s_night) {
        if (s_clip != Clip::Sleep) {
            Begin(Clip::Sleep, false);
        } else if (s_ms >= s_dur) {
            s_ms = 0;
        }
        return;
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
        LifePick();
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
    if (s_drowsy_phase == 1 && s_clip == Clip::Yawn && s_ms >= s_dur) {
        s_drowsy_phase = 2;
        Begin(Clip::Nap, false);
        return;
    }
    if (s_drowsy_phase == 2 && s_clip == Clip::Nap && s_ms >= s_dur) {
        if (s_energy <= 28 && !s_company && !ClimateActive()) {
            s_drowsy_phase = 3;
            s_sleep_hold = true;
            NoteSleep();
            Begin(Clip::Sleep, false);
        } else {
            s_drowsy_phase = 0;
            LifePick();
        }
        return;
    }
    if (s_skip || s_ms >= s_dur) {
        s_skip = false;
        if (s_drowsy_phase == 0 && s_drowsy >= 22000) {
            s_drowsy_phase = 1;
            Begin(Clip::Yawn, false);
            return;
        }
        LifePick();
    }
}

uint16_t PixColor(char ch) {
    switch (ch) {
        case 'o':
            return s_outline_c;
        case 'b':
            return s_fill_c;
        case 'k':
            return kPixInk;
        case 'p':
            return s_blush_c;
        case 'h':
        case 'z':
            return kPixWhite;
        case 'l':
            return kPixLeaf;
        case 'g':
            return kPixLeafEdge;
        case 's':
            return kPixShadow;
        default:
            return 0;
    }
}

void FillCell(int gx, int gy, uint16_t color) {
    if (static_cast<unsigned>(gx) >= kMochiN || static_cast<unsigned>(gy) >= kMochiN) {
        return;
    }
    uint16_t* fb = display_fb();
    const int x0 = kPixOrigin + gx * kPixScale;
    const int y0 = kPixOrigin + gy * kPixScale;
    for (int dy = 0; dy < kPixScale; ++dy) {
        uint16_t* row = fb + (y0 + dy) * kScreenW + x0;
        for (int dx = 0; dx < kPixScale; ++dx) {
            row[dx] = color;
        }
    }
}

void BlitMochi(const char grid[kMochiN][kMochiN + 1]) {
    for (int gy = 0; gy < kMochiN; ++gy) {
        for (int gx = 0; gx < kMochiN; ++gx) {
            const uint16_t color = PixColor(grid[gy][gx]);
            if (color != 0) {
                FillCell(gx, gy, color);
            }
        }
    }
}

MochiFace FaceNow() {
    if (s_clip == Clip::Sleep || s_clip == Clip::Nap) {
        return MochiFace::Sleep;
    }
    if (s_clip == Clip::Yawn) {
        return MochiFace::Yawn;
    }
    if (s_clip == Clip::Happy || s_clip == Clip::Heart || s_clip == Clip::Bounce || s_clip == Clip::Hop) {
        return MochiFace::Happy;
    }
    if (s_clip == Clip::Surprised || s_clip == Clip::Loud) {
        return MochiFace::Surprised;
    }
    if (s_clip == Clip::Curious || s_clip == Clip::Sprout) {
        return MochiFace::Curious;
    }
    if (s_clip == Clip::Shy) {
        return MochiFace::Shy;
    }
    if ((s_clock % 2200) < 180) {
        return MochiFace::Blink;
    }
    return MochiFace::Idle;
}

int LeafBobNow() {
    if (s_clip == Clip::Sprout) {
        return ((s_clock / 180) & 1) != 0 ? -1 : 0;
    }
    return 0;
}

int HopNow() {
    if (s_clip == Clip::Happy || s_clip == Clip::Heart || s_clip == Clip::Surprised) {
        return -1;
    }
    if (s_clip == Clip::Hop || s_clip == Clip::Loud) {
        const int raw_u = s_dur > 0 ? s_ms * 256 / s_dur : 0;
        return raw_u < 160 ? -1 : 0;
    }
    if (s_clip == Clip::Bounce) {
        return ((s_ms / 250) & 1) != 0 ? -1 : 0;
    }
    return 0;
}

void DrawExtras() {
    if (s_clip == Clip::Heart) {
        FillCell(28, 8, kPixHeart);
        FillCell(30, 8, kPixHeart);
        FillCell(27, 9, kPixHeart);
        FillCell(28, 9, kPixHeart);
        FillCell(29, 9, kPixHeart);
        FillCell(30, 9, kPixHeart);
        FillCell(31, 9, kPixHeart);
        FillCell(28, 10, kPixHeart);
        FillCell(29, 10, kPixHeart);
        FillCell(30, 10, kPixHeart);
        FillCell(29, 11, kPixHeart);
    } else if (s_clip == Clip::Surprised || s_clip == Clip::Loud || s_clip == Clip::Hot) {
        const int bob = (s_clock / 180) & 1;
        FillCell(30, 12 + bob, kPixSweat);
        FillCell(30, 13 + bob, kPixSweat);
    } else if (s_clip == Clip::Humid) {
        const int fall = (s_clock / 180) % 4;
        FillCell(30, 10 + fall, kPixSweat);
    } else if (s_clip == Clip::Dry) {
        FillCell(30, 16, kPixSweat);
    }
}

void DrawMochi() {
    EnsureSkin();
    char grid[kMochiN][kMochiN + 1];
    mochi_pixel_compose(grid, FaceNow(), HopNow(), LeafBobNow());
    BlitMochi(grid);
    DrawExtras();
}

}  // namespace

void mochi_next() {
    s_skip = true;
}

void mochi_pet(MochiPet kind) {
    const int64_t now = esp_timer_get_time();
    if (kind == MochiPet::Here) {
        s_pet_seen_us.store(now);
        return;
    }
    uint8_t act = kActWake;
    if (kind == MochiPet::Poke) {
        act = kActPoke;
    } else if (kind == MochiPet::Hello) {
        act = kActHello;
    } else if (kind == MochiPet::Night) {
        act = kActNight;
    }
    s_pet_act.store(act);
    if (kind != MochiPet::Night) {
        s_pet_seen_us.store(now);
    }
}

void ApplyPet(int dt) {
    const int64_t now = esp_timer_get_time();
    const int64_t seen = s_pet_seen_us.load();
    s_company = seen > 0 && now - seen < kCompanyUs;
    if (s_poke_lock > 0) {
        s_poke_lock -= dt;
        if (s_poke_lock < 0) {
            s_poke_lock = 0;
        }
    }
    const uint8_t act = s_pet_act.exchange(0);
    if (act == kActNight) {
        if (!s_night) {
            NoteSleep();
        }
        s_night = true;
        s_hello_follow = false;
        s_greet_ms = 0;
        LeaveSleep();
        Begin(Clip::Sleep, false);
    } else if (act == kActPoke) {
        if (s_poke_lock <= 0) {
            s_night = false;
            s_sleep_noted = false;
            LeaveSleep();
            s_hello_follow = false;
            s_greet_ms = 0;
            s_social -= 22;
            AddBond(1);
            if (s_social < 28) {
                s_social = 28;
                s_poke_lock = 12000;
                s_social_acc = 0;
                Begin(Clip::Shy, true);
            } else {
                Begin(Clip::Hop, true);
            }
        }
    } else if (act == kActHello) {
        s_night = false;
        s_sleep_noted = false;
        LeaveSleep();
        s_hello_follow = true;
        s_greet_ms = 4500;
        if (s_social > 8) {
            s_social -= 6;
        }
        AddBond(1);
        Begin(Clip::Surprised, true);
    } else if (act == kActWake) {
        s_night = false;
        s_sleep_noted = false;
        LeaveSleep();
        if (!s_was_company) {
            s_hello_follow = false;
            AddBond(2);
            Begin(Clip::Curious, true);
        }
    }
    if (!s_was_company && s_company && act == 0) {
        AddBond(1);
    }
    s_was_company = s_company;
}

void mochi_live(float dt_sec, bool visible, bool entered) {
    LoadPet();
    if (entered && visible) {
        s_mic_arm = kMicArmMs;
        s_prev_beat = 0;
        s_rng.s = static_cast<uint32_t>(esp_timer_get_time()) | 1u;
        if (!s_night && !s_sleep_hold) {
            Begin(Clip::Bounce, false);
        }
        mic_on_enter();
        ESP_LOGI(kTag, "enter");
    }
    if (visible) {
        mic_poll(dt_sec);
    }

    int dt = static_cast<int>(dt_sec * 1000.0f);
    if (dt < 1) {
        dt = 1;
    } else if (dt > 80) {
        dt = 80;
    }
    s_clock += dt;
    ApplyPet(dt);
    Drift(dt);
    UpdateClimate();
    if (visible) {
        UpdateMic(dt);
    }
    Advance(dt);
    Publish();
}

void mochi_skin(uint8_t* r, uint8_t* g, uint8_t* b) {
    EnsureSkin();
    const uint32_t ink = s_skin.load();
    *r = static_cast<uint8_t>((ink >> 16) & 0xFF);
    *g = static_cast<uint8_t>((ink >> 8) & 0xFF);
    *b = static_cast<uint8_t>(ink & 0xFF);
}

void mochi_skin_apply(uint8_t r, uint8_t g, uint8_t b) {
    const uint32_t ink = (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
    s_skin.store(ink);
    nvs_handle_t handle = 0;
    if (nvs_open("mochi", NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    if (nvs_set_u32(handle, "skin", ink) == ESP_OK) {
        nvs_commit(handle);
    }
    nvs_close(handle);
}

void mochi_status(MochiStatus* out) {
    if (out == nullptr) {
        return;
    }
    const Pub& slot = s_pub[s_pub_i.load()];
    std::memcpy(out->line, slot.line, sizeof(out->line));
    out->energy = slot.energy;
    out->bond = slot.bond;
    out->social = slot.social;
    out->company = slot.company;
    out->asleep = slot.asleep;
    if (out->line[0] == '\0') {
        std::strncpy(out->line, "它在。", sizeof(out->line) - 1);
        out->line[sizeof(out->line) - 1] = '\0';
    }
}

void mochi_frame(float dt_sec, bool entered) {
    (void)dt_sec;
    (void)entered;
    const int64_t t0 = esp_timer_get_time();
    std::memset(display_fb(), 0, kScreenW * kScreenH * sizeof(uint16_t));
    DrawMochi();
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
