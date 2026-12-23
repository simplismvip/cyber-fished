#include "provision_radio.hpp"

#include <stdio.h>

static int g_fails = 0;

static void Expect(bool ok, const char* name) {
    if (!ok) {
        printf("FAIL %s\n", name);
        ++g_fails;
    }
}

int main() {
    Expect(provision_scan_before_ap(), "scan nearby networks before starting the SoftAP");
    Expect(!provision_scan_while_ap_up(), "do not scan while the SoftAP is up");
    Expect(!provision_use_apsta(), "portal uses AP-only after the scan");

    if (g_fails != 0) {
        printf("%d failed\n", g_fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
