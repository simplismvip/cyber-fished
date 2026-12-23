#pragma once

#include <cstddef>
#include <cstring>

// 配网表单解析。单独放头文件是为了让主机测试能直接覆盖到：
// 字段被截断或丢弃时屏幕照样显示「配网成功」，这类错误必须能测出来。

// ESP32 的 SSID 上限是 32 字节；WPA2 密码上限 64 字节（8~63 字符，或 64 位十六进制 PMK）。
constexpr std::size_t kProvSsidMax = 32;
constexpr std::size_t kProvPassMax = 64;
// 缓冲区多留 1 字节放结尾的 '\0'，nvs_set_str / nvs_get_str 才能处理满长度的值。
constexpr std::size_t kProvSsidCap = kProvSsidMax + 1;
constexpr std::size_t kProvPassCap = kProvPassMax + 1;
// 一个字段 URL 编码后最坏每字节变成 %XX，占 3 字节。
constexpr std::size_t kProvRawCap = kProvPassMax * 3 + 1;

enum class FieldResult { Missing, Ok, TooLong };

inline int ProvHexVal(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

// 放不下或转义不完整时返回 false，out 置空。
// 不能在放不下时截断：截断会存进一个差一个字节的凭证，设备重启后连不上，
// 而屏幕上还是「配网成功」。
inline bool ProvUrlDecode(const char* in, char* out, std::size_t out_len) {
    if (out == nullptr || out_len == 0) {
        return false;
    }
    out[0] = '\0';
    if (in == nullptr) {
        return false;
    }
    std::size_t o = 0;
    for (std::size_t i = 0; in[i] != '\0'; ++i) {
        char c = in[i];
        if (c == '+') {
            c = ' ';
        } else if (c == '%') {
            if (in[i + 1] == '\0' || in[i + 2] == '\0') {
                out[0] = '\0';
                return false;
            }
            const int hi = ProvHexVal(in[i + 1]);
            const int lo = ProvHexVal(in[i + 2]);
            if (hi < 0 || lo < 0) {
                out[0] = '\0';
                return false;
            }
            c = static_cast<char>((hi << 4) | lo);
            i += 2;
        }
        if (o + 1 >= out_len) {
            out[0] = '\0';
            return false;
        }
        out[o++] = c;
    }
    out[o] = '\0';
    return true;
}

// 空值（key=）算 Missing：密码留空表示连开放网络，SSID 留空由调用方报错。
inline FieldResult ProvParseField(const char* body, const char* key, char* out, std::size_t out_len) {
    if (out == nullptr || out_len == 0) {
        return FieldResult::TooLong;
    }
    out[0] = '\0';
    if (body == nullptr || key == nullptr) {
        return FieldResult::Missing;
    }
    const std::size_t key_len = std::strlen(key);
    const char* p = body;
    while (*p != '\0') {
        const char* amp = std::strchr(p, '&');
        const std::size_t seg_len = amp != nullptr ? static_cast<std::size_t>(amp - p) : std::strlen(p);
        if (seg_len > key_len + 1 && p[key_len] == '=' && std::strncmp(p, key, key_len) == 0) {
            const std::size_t copy = seg_len - key_len - 1;
            if (copy >= kProvRawCap) {
                return FieldResult::TooLong;
            }
            char tmp[kProvRawCap] = {};
            std::memcpy(tmp, p + key_len + 1, copy);
            tmp[copy] = '\0';
            return ProvUrlDecode(tmp, out, out_len) ? FieldResult::Ok : FieldResult::TooLong;
        }
        if (amp == nullptr) {
            break;
        }
        p = amp + 1;
    }
    return FieldResult::Missing;
}
