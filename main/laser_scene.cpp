#include "laser_scene.hpp"

#include "fx.hpp"

namespace {

constexpr int kBeams = 3;
constexpr int kHist = 4;
constexpr int kOx = 120;
constexpr int kOy = 214;

struct Beam {
    uint8_t phase;
    uint8_t speed;
    uint8_t amp;
    uint16_t color;
    int16_t hx[kHist];
    int16_t hy[kHist];
    uint8_t hn;
};

Beam s_beams[kBeams];
uint16_t s_frame = 0;
bool s_ready = false;

void Init() {
    s_beams[0] = {0, 2, 39, Rgb565(80, 255, 255), {}, {}, 0};
    s_beams[1] = {86, 1, 35, Rgb565(255, 60, 180), {}, {}, 0};
    s_beams[2] = {171, 3, 22, Rgb565(140, 255, 90), {}, {}, 0};
    s_ready = true;
}

void RayEnd(int dx, int dy, int& ox, int& oy) {
    int best = 100000;
    if (dx > 0) {
        best = (238 - kOx) * 127 / dx;
    } else if (dx < 0) {
        best = (1 - kOx) * 127 / dx;
    }
    if (dy > 0) {
        const int t = (238 - kOy) * 127 / dy;
        if (t < best) {
            best = t;
        }
    } else if (dy < 0) {
        const int t = (1 - kOy) * 127 / dy;
        if (t < best) {
            best = t;
        }
    }
    if (best < 0) {
        best = 0;
    }
    if (best > 400) {
        best = 400;
    }
    ox = kOx + dx * best / 127;
    oy = kOy + dy * best / 127;
}

void Emitter() {
    FillEll(kOx, kOy, 8, 5, Rgb565(90, 40, 20), 3);
    FillEll(kOx, kOy, 3, 2, Rgb565(255, 244, 220), 0);
}

void Sparks(int x, int y, int dirx, int diry, uint16_t color, int n) {
    for (int k = 0; k < n; ++k) {
        const int spread = (k - n / 2) * 7;
        const int rc = Cos256(spread);
        const int rs = Sin256(spread);
        const int sdx = (dirx * rc - diry * rs) / 127;
        const int sdy = (dirx * rs + diry * rc) / 127;
        const int length = 8 + ((static_cast<int>(s_frame) * 3 + k * 5) % 10);
        AddLine(x, y, x + sdx * length / 127, y + sdy * length / 127, color, 0);
    }
}

void DrawBeam(Beam& beam) {
    beam.phase = static_cast<uint8_t>(beam.phase + beam.speed);
    const int swing = Sin256(beam.phase) * beam.amp / 127;
    const int dirx = Sin256(swing);
    const int diry = -Cos256(swing);
    int x1 = kOx;
    int y1 = kOy;
    RayEnd(dirx, diry, x1, y1);
    for (int age = 0; age < beam.hn; ++age) {
        const int fade = 50 + age * 40;
        AddLine(kOx, kOy, beam.hx[age], beam.hy[age], Dim565(beam.color, fade, 255), 3);
    }
    AddLine(kOx, kOy, x1, y1, Rgb565(255, 255, 255), 1);
    AddLine(kOx, kOy, x1, y1, beam.color, 4);
    Sparks(x1, y1, dirx, diry, beam.color, 6 + (static_cast<int>(s_frame) + beam.amp) % 3);
    AddPlot(x1, y1, Rgb565(255, 255, 255));
    if (beam.hn < kHist) {
        beam.hx[beam.hn] = static_cast<int16_t>(x1);
        beam.hy[beam.hn] = static_cast<int16_t>(y1);
        beam.hn = static_cast<uint8_t>(beam.hn + 1);
        return;
    }
    for (int i = 0; i < kHist - 1; ++i) {
        beam.hx[i] = beam.hx[i + 1];
        beam.hy[i] = beam.hy[i + 1];
    }
    beam.hx[kHist - 1] = static_cast<int16_t>(x1);
    beam.hy[kHist - 1] = static_cast<int16_t>(y1);
}

}  // namespace

void laser_frame(float dt_sec) {
    (void)dt_sec;
    if (!s_ready) {
        Init();
    }
    display_copy_bg(true);
    s_frame = static_cast<uint16_t>(s_frame + 1);
    Emitter();
    for (Beam& beam : s_beams) {
        DrawBeam(beam);
    }
    display_flush_full();
}
