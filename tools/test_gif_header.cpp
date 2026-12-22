#include "gif_header.hpp"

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
    uint8_t hdr[kGifHeader];
    GifFillHeader(hdr, 12, 90, payload, sizeof(payload));

    Expect(memcmp(hdr, "GF30", 4) == 0, "magic");
    Expect(hdr[4] == 12 && hdr[5] == 0, "frames");
    Expect(hdr[6] == 90 && hdr[7] == 0, "delay");
    Expect(GifHeaderOk(hdr), "header ok");

    const uint32_t crc = GifCrc32(0, payload, sizeof(payload));
    Expect(crc == 0x3fca88c5u, "crc matches zlib");
    Expect(GifHeaderCrc(hdr) == crc, "stored crc");

    Expect(GifUploadBytes(1) == 4 + kGifFrameBytes, "one frame bytes");
    Expect(GifUploadBytes(12) == 4 + 12 * kGifFrameBytes, "twelve frame bytes");
    Expect(GifFramesOk(1) && GifFramesOk(12) && !GifFramesOk(0) && !GifFramesOk(13), "frame range");
    Expect(GifDelayMs(10) == 40 && GifDelayMs(90) == 90 && GifDelayMs(900) == 400, "delay clamp");

    hdr[0] = 'X';
    Expect(!GifHeaderOk(hdr), "bad magic");
    GifFillHeader(hdr, 0, 90, payload, sizeof(payload));
    Expect(!GifHeaderOk(hdr), "zero frames");

    if (g_fails) {
        printf("%d failed\n", g_fails);
        return 1;
    }
    printf("ok\n");
    return 0;
}
