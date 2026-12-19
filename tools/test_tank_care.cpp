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
    tank_care_advance_for_test(3);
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

    tank_care_reset_for_test();
    tank_care_restore_for_test(85, 10000, 0);
    tank_care_set_clock_for_test(false, 0);
    tank_care_advance_for_test(360);
    Expect(tank_care_oxygen() == 83, "invalid clock ticks oxygen");
    tank_care_set_clock_for_test(true, 10000 + 960);
    tank_care_poll(0);
    tank_care_flush();
    Expect(tank_care_oxygen() == 80, "catch-up from boot snapshot once");
    tank_care_start_air();
    tank_care_advance_for_test(12);
    Expect(tank_care_oxygen() == 100, "air after catch-up");
    tank_care_poll(0);
    tank_care_flush();
    Expect(tank_care_oxygen() == 100, "catch-up does not rerun");

    tank_care_reset_for_test();
    tank_care_restore_for_test(85, 10000, 1000);
    tank_care_set_clock_for_test(false, 0);
    tank_care_note_eaten();
    Expect(tank_care_fed_at_for_test() == 1000, "invalid clock keeps previous fed_at");
    tank_care_advance_for_test(120);
    Expect(tank_care_fed_min() == 2, "eat while clock invalid");
    tank_care_set_clock_for_test(true, 20000);
    tank_care_poll(0);
    tank_care_flush();
    Expect(tank_care_fed_min() == 2, "late clock keeps this boot feed");
    Expect(!tank_care_hungry(), "late clock does not restore old hunger");
    Expect(tank_care_fed_at_for_test() == 20000 - 120, "late clock writes real fed_at");

    tank_care_reset_for_test();
    tank_care_restore_for_test(85, 10000, 10000 - 50 * 60);
    tank_care_set_clock_for_test(false, 0);
    tank_care_advance_for_test(60);
    Expect(!tank_care_hungry(), "invalid clock hunger from boot");
    tank_care_set_clock_for_test(true, 10060);
    tank_care_poll(0);
    tank_care_flush();
    Expect(tank_care_hungry(), "late clock uses saved fed_at");
    Expect(tank_care_fed_min() == 51, "late clock fed min from nvs");

    tank_care_reset_for_test();
    tank_care_restore_for_test(85, 10000, 0);
    tank_care_set_clock_for_test(true, 10000 + 360);
    tank_care_poll(0);
    tank_care_flush();
    Expect(tank_care_oxygen() == 83, "valid clock catch-up at boot");

    tank_care_reset_for_test();
    tank_care_note_noise_for_test(true, true, 40.0f, 2.0f);
    tank_care_note_noise_for_test(true, true, 53.0f, 0.05f);
    Expect(tank_care_scared(), "scare before mic drop");
    tank_care_note_noise_for_test(false, false, 80.0f, 0.05f);
    Expect(!tank_care_scared(), "mic drop clears scare");
    Expect(std::strcmp(tank_care_hear(), "none") == 0, "mic drop hear none");

    tank_care_reset_for_test();
    tank_care_restore_for_test(85, 10000, 0);
    tank_care_set_clock_for_test(false, 0);
    tank_care_advance_for_test(360);
    Expect(tank_care_oxygen() == 83, "pre-air oxygen ticked");
    tank_care_start_air();
    tank_care_advance_for_test(12);
    Expect(tank_care_oxygen() == 100, "air finished before clock");
    tank_care_set_clock_for_test(true, 10000 + 960);
    tank_care_poll(0);
    tank_care_flush();
    Expect(tank_care_oxygen() == 100, "late clock keeps aeration oxygen");

    tank_care_reset_for_test();
    tank_care_restore_for_test(85, 10000, 0);
    tank_care_set_clock_for_test(false, 0);
    tank_care_advance_for_test(360);
    tank_care_start_air();
    Expect(tank_care_airing(), "air running before clock");
    tank_care_set_clock_for_test(true, 10000 + 960);
    tank_care_poll(0);
    tank_care_flush();
    Expect(tank_care_airing(), "late clock keeps aeration running");
    tank_care_advance_for_test(12);
    Expect(!tank_care_airing(), "air ends after late clock");
    Expect(tank_care_oxygen() == 100, "air after late clock restores oxygen");

    tank_care_reset_for_test();
    tank_care_note_noise_for_test(true, true, 40.0f, -1.0f);
    tank_care_note_noise_for_test(true, true, 40.0f, 2.0f);
    Expect(std::strcmp(tank_care_hear(), "quiet") == 0, "negative hear dt ignored");

    tank_care_reset_for_test();
    tank_care_set_fish(3);
    tank_care_advance_for_test(180);
    Expect(tank_care_oxygen() == 84, "three fish keep the old oxygen step");
    tank_care_advance_for_test(40 * 60 - 180);
    Expect(tank_care_hungry(), "three fish keep the old hunger time");

    tank_care_reset_for_test();
    tank_care_set_fish(5);
    tank_care_advance_for_test(107);
    Expect(tank_care_oxygen() == 85, "five fish have not finished a faster oxygen step");
    tank_care_advance_for_test(1);
    Expect(tank_care_oxygen() == 84, "five fish drop oxygen sooner");
    tank_care_advance_for_test(24 * 60 - 108);
    Expect(tank_care_hungry(), "five fish get hungry sooner");

    tank_care_reset_for_test();
    tank_care_set_fish(1);
    tank_care_advance_for_test(539);
    Expect(tank_care_oxygen() == 85, "one fish holds oxygen past the three-fish step");
    tank_care_advance_for_test(1);
    Expect(tank_care_oxygen() == 84, "one fish drops oxygen later");
    tank_care_advance_for_test(40 * 60);
    Expect(!tank_care_hungry(), "one fish stays fed past the three-fish hunger time");
    tank_care_advance_for_test(120 * 60 - 40 * 60 - 540);
    Expect(tank_care_hungry(), "one fish gets hungry later");

    tank_care_reset_for_test();
    tank_care_set_fish(0);
    tank_care_advance_for_test(40 * 60);
    Expect(tank_care_oxygen() == 85, "empty tank keeps oxygen");
    Expect(!tank_care_hungry(), "empty tank does not get hungry");

    tank_care_reset_for_test();
    tank_care_restore_for_test(85, 10000, 0);
    tank_care_set_fish(5);
    tank_care_set_clock_for_test(true, 10000 + 216);
    tank_care_poll(0);
    tank_care_flush();
    Expect(tank_care_oxygen() == 83, "catch-up uses the saved fish count");

    if (g_fails != 0) {
        return 1;
    }
    std::printf("PASS\n");
    return 0;
}
