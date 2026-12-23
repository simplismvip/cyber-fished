#include "provision_policy.hpp"

#include <stdio.h>

static int g_fails = 0;

static void Expect(bool ok, const char* name) {
    if (!ok) {
        printf("FAIL %s\n", name);
        ++g_fails;
    }
}

int main() {
    {
        const ProvisionBoot boot = provision_boot(3, false);
        Expect(boot.scene == 3, "no credentials keeps the saved scene");
        Expect(!boot.start_portal, "no credentials does not auto-open the portal");
    }
    {
        const ProvisionBoot boot = provision_boot(16, false);
        Expect(boot.scene == 16, "no credentials may stay on the provision scene");
        Expect(!boot.start_portal, "staying on provision scene still does not auto-open");
    }
    {
        const ProvisionBoot boot = provision_boot(0, true);
        Expect(boot.scene == 0, "saved credentials keep the tank scene");
        Expect(!boot.start_portal, "saved credentials do not auto-open the portal");
    }
    {
        const ProvisionBoot boot = provision_boot(16, true);
        Expect(boot.scene == 0, "after credentials exist, boot leaves the provision scene");
        Expect(!boot.start_portal, "credentialed boot does not auto-open the portal");
    }

    Expect(!provision_auto_portal_on_sta_fail(), "STA failure does not auto-open the portal");

    Expect(provision_long_press(0) == LongPressAction::EnterProvision,
           "long press on tank enters provision");
    Expect(provision_long_press(11) == LongPressAction::EnterProvision,
           "long press on clock enters provision");
    Expect(provision_long_press(16) == LongPressAction::EnterProvision,
           "long press on provision enters provision");

    Expect(provision_short_press(16, true) == ShortPressAction::CancelPortal,
           "short press cancels an open portal");
    Expect(provision_short_press(16, false) == ShortPressAction::NextScene,
           "short press on idle provision switches scene");
    Expect(provision_short_press(0, false) == ShortPressAction::NextScene,
           "short press on tank switches scene");

    if (g_fails != 0) {
        printf("%d failed\n", g_fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
