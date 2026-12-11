#include "assets.hpp"

#include "display.hpp"

#include <esp_log.h>

#include <cstring>

namespace {

constexpr const char* kTag = "assets";

extern const uint8_t kSpriteStart[] asm("_binary_sprites_bin_start");
extern const uint8_t kSpriteEnd[] asm("_binary_sprites_bin_end");
extern const uint8_t kFontStart[] asm("_binary_font_bin_start");
extern const uint8_t kFontEnd[] asm("_binary_font_bin_end");

Sprite s_sprites[kSpCount];

struct Glyph {
    uint16_t cp = 0;
    uint8_t size = 0;
    uint8_t w = 0;
    uint8_t h = 0;
    uint8_t advance = 0;
    const uint8_t* bits = nullptr;
};

constexpr int kMaxGlyphs = 64;
Glyph s_glyphs[kMaxGlyphs];
int s_glyph_count = 0;

uint16_t ReadU16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

uint32_t ReadU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24));
}

uint32_t NextCp(const char*& s) {
    const auto* p = reinterpret_cast<const uint8_t*>(s);
    if (p[0] == 0) {
        return 0;
    }
    if (p[0] < 0x80) {
        s += 1;
        return p[0];
    }
    if ((p[0] & 0xE0) == 0xC0 && p[1] != 0) {
        const uint32_t cp = ((p[0] & 0x1F) << 6) | (p[1] & 0x3F);
        s += 2;
        return cp;
    }
    if ((p[0] & 0xF0) == 0xE0 && p[1] != 0 && p[2] != 0) {
        const uint32_t cp = ((p[0] & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        s += 3;
        return cp;
    }
    s += 1;
    return 0;
}

const Glyph* FindGlyph(uint32_t cp, int size) {
    for (int i = 0; i < s_glyph_count; ++i) {
        if (s_glyphs[i].cp == cp && s_glyphs[i].size == size) {
            return &s_glyphs[i];
        }
    }
    return nullptr;
}

int AdvanceOf(int size) { return size == 2 ? 16 : 8; }

}  // namespace

void assets_init() {
    const size_t sprite_len = static_cast<size_t>(kSpriteEnd - kSpriteStart);
    if (sprite_len < 8 || std::memcmp(kSpriteStart, "FSP1", 4) != 0) {
        ESP_LOGE(kTag, "bad sprite pack");
        return;
    }
    const int count = ReadU16(kSpriteStart + 4);
    for (int i = 0; i < count; ++i) {
        const uint8_t* e = kSpriteStart + 8 + i * 16;
        const int id = ReadU16(e);
        const int w = ReadU16(e + 2);
        const int h = ReadU16(e + 4);
        const uint32_t rgb_off = ReadU32(e + 8);
        const uint32_t a_off = ReadU32(e + 12);
        if (id < 0 || id >= kSpCount || w <= 0 || h <= 0) {
            continue;
        }
        const size_t rgb_bytes = static_cast<size_t>(w) * h * 2;
        const size_t a_bytes = static_cast<size_t>(w) * h;
        if (rgb_off + rgb_bytes > sprite_len || a_off + a_bytes > sprite_len) {
            ESP_LOGE(kTag, "sprite %d out of range", id);
            continue;
        }
        s_sprites[id].w = w;
        s_sprites[id].h = h;
        s_sprites[id].rgb = reinterpret_cast<const uint16_t*>(kSpriteStart + rgb_off);
        s_sprites[id].alpha = kSpriteStart + a_off;
    }

    const size_t font_len = static_cast<size_t>(kFontEnd - kFontStart);
    if (font_len < 8 || std::memcmp(kFontStart, "FNT1", 4) != 0) {
        ESP_LOGE(kTag, "bad font pack");
        return;
    }
    const int glyphs = ReadU16(kFontStart + 4);
    s_glyph_count = 0;
    for (int i = 0; i < glyphs && s_glyph_count < kMaxGlyphs; ++i) {
        const uint8_t* e = kFontStart + 8 + i * 12;
        const uint32_t off = ReadU32(e + 8);
        const int nbytes = ReadU16(e + 6);
        if (off + static_cast<uint32_t>(nbytes) > font_len) {
            continue;
        }
        Glyph& g = s_glyphs[s_glyph_count++];
        g.cp = ReadU16(e);
        g.size = e[2];
        g.w = e[3];
        g.h = e[4];
        g.advance = e[5];
        g.bits = kFontStart + off;
    }
    ESP_LOGI(kTag, "sprites %d, glyphs %d", count, s_glyph_count);
}

const Sprite* assets_sprite(int id) {
    if (id < 0 || id >= kSpCount || s_sprites[id].rgb == nullptr) {
        return nullptr;
    }
    return &s_sprites[id];
}

int font_measure(const char* utf8, int size) {
    int width = 0;
    const char* s = utf8;
    while (s != nullptr && *s != 0) {
        const uint32_t cp = NextCp(s);
        if (cp == ' ') {
            width += AdvanceOf(size);
            continue;
        }
        const Glyph* g = FindGlyph(cp, size);
        width += g != nullptr ? g->advance : AdvanceOf(size);
    }
    return width;
}

void font_draw(int x, int y, const char* utf8, int size, uint16_t color) {
    uint16_t* fb = display_fb();
    if (fb == nullptr || utf8 == nullptr) {
        return;
    }
    int min_y = kScreenH;
    int max_y = 0;
    const char* s = utf8;
    while (*s != 0) {
        const uint32_t cp = NextCp(s);
        if (cp == ' ') {
            x += AdvanceOf(size);
            continue;
        }
        const Glyph* g = FindGlyph(cp, size);
        if (g == nullptr) {
            x += AdvanceOf(size);
            continue;
        }
        const int stride = (g->w + 7) >> 3;
        if (y < min_y) {
            min_y = y;
        }
        if (y + g->h > max_y) {
            max_y = y + g->h;
        }
        for (int row = 0; row < g->h; ++row) {
            const int yy = y + row;
            if ((unsigned)yy >= kScreenH) {
                continue;
            }
            const uint8_t* bits = g->bits + row * stride;
            for (int col = 0; col < g->w; ++col) {
                if ((bits[col >> 3] & (0x80 >> (col & 7))) == 0) {
                    continue;
                }
                const int xx = x + col;
                if ((unsigned)xx >= kScreenW) {
                    continue;
                }
                fb[yy * kScreenW + xx] = color;
            }
        }
        x += g->advance;
    }
    if (max_y > min_y) {
        display_dirty_add(min_y, max_y - min_y);
    }
}
