#include "photo_header.hpp"

#include <stdio.h>
#include <string.h>

static int g_fails = 0;

static void Expect(bool ok, const char* name) {
    if (!ok) {
        printf("FAIL %s\n", name);
        ++g_fails;
    }
}

int main() {
    uint8_t payload[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    uint8_t hdr[kPhotoHeader];
    PhotoFillHeader(hdr, payload, sizeof(payload));

    Expect(memcmp(hdr, "PH24", 4) == 0, "magic");
    Expect(hdr[4] == 120 && hdr[5] == 0, "width");
    Expect(hdr[6] == 120 && hdr[7] == 0, "height");
    Expect(PhotoHeaderOk(hdr), "header ok");

    const uint32_t crc = PhotoCrc32(0, payload, sizeof(payload));
    const uint32_t stored = static_cast<uint32_t>(hdr[8]) | (static_cast<uint32_t>(hdr[9]) << 8) |
                            (static_cast<uint32_t>(hdr[10]) << 16) | (static_cast<uint32_t>(hdr[11]) << 24);
    Expect(stored == crc, "crc");

    hdr[0] = 'X';
    Expect(!PhotoHeaderOk(hdr), "bad magic");

    if (g_fails) {
        printf("%d failed\n", g_fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
