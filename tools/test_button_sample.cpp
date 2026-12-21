#include "button_logic.hpp"

#include <stdio.h>

static int g_fails = 0;

static void Expect(bool ok, const char* name) {
    if (!ok) {
        printf("FAIL %s\n", name);
        ++g_fails;
    }
}

static ButtonEvent SampleRange(ButtonLogic& logic, int64_t start_us, int64_t end_us, int64_t step_us,
                               int64_t down_at, int64_t up_at) {
    ButtonEvent seen = ButtonEvent::None;
    for (int64_t t = start_us; t <= end_us; t += step_us) {
        const bool down = t >= down_at && t < up_at;
        const ButtonEvent ev = logic.Feed(down, t);
        if (ev != ButtonEvent::None) {
            seen = ev;
        }
    }
    return seen;
}

int main() {
    constexpr int64_t kArm = 300000;
    constexpr int64_t kDown = kArm + 20000;
    constexpr int64_t kUp = kDown + 80000;

    {
        ButtonLogic logic;
        logic.Arm(kArm);
        const ButtonEvent ev =
            SampleRange(logic, kArm, kArm + 340000, 170000, kDown, kUp);
        Expect(ev == ButtonEvent::None, "170ms sampling misses an 80ms tap");
    }

    {
        ButtonLogic logic;
        logic.Arm(kArm);
        const ButtonEvent ev = SampleRange(logic, kArm, kArm + 200000, 10000, kDown, kUp);
        Expect(ev == ButtonEvent::Short, "10ms sampling catches an 80ms tap");
    }

    {
        ButtonLogic logic;
        logic.Arm(kArm);
        const ButtonEvent ev =
            SampleRange(logic, kArm, kArm + 200000, 10000, kDown, kDown + 20000);
        Expect(ev == ButtonEvent::None, "tap shorter than 40ms is ignored");
    }

    {
        ButtonLogic logic;
        logic.Arm(kArm);
        ButtonEvent seen = ButtonEvent::None;
        const int64_t down_at = kArm + 20000;
        for (int64_t t = kArm; t <= down_at + 900000; t += 10000) {
            const bool down = t >= down_at && t < down_at + 850000;
            const ButtonEvent ev = logic.Feed(down, t);
            if (ev != ButtonEvent::None) {
                if (seen == ButtonEvent::Long && ev == ButtonEvent::Short) {
                    Expect(false, "long press does not also emit short");
                }
                seen = ev;
            }
        }
        Expect(seen == ButtonEvent::Long, "hold of 800ms is a long press");
    }

    {
        ButtonLogic logic;
        logic.Arm(kArm);
        const ButtonEvent ev = SampleRange(logic, 0, kArm - 10000, 10000, 20000, 100000);
        Expect(ev == ButtonEvent::None, "press before arm time is ignored");
    }

    if (g_fails) {
        printf("%d failed\n", g_fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
