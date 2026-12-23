// 主机测试：c++ -std=c++17 -Imain tools/test_provision_form.cpp -o /tmp/test_provision_form
#include "provision_form.hpp"

#include <cstdio>
#include <cstring>
#include <string>

static int g_fails = 0;

static void Expect(bool ok, const char* name) {
    if (!ok) {
        std::printf("FAIL %s\n", name);
        ++g_fails;
    }
}

static std::string Encoded(const std::string& raw) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (const char ch : raw) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(ch);
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4]);
            out.push_back(hex[c & 0x0F]);
        }
    }
    return out;
}

int main() {
    char ssid[kProvSsidCap] = {};
    char pass[kProvPassCap] = {};

    {   // 满长度 32 字节 SSID 必须原样通过，旧实现会静默砍掉最后一个字节。
        const std::string raw(32, 'A');
        const std::string body = "ssid=" + Encoded(raw) + "&pass=";
        Expect(ProvParseField(body.c_str(), "ssid", ssid, sizeof(ssid)) == FieldResult::Ok,
               "32-byte ssid accepted");
        Expect(std::strlen(ssid) == 32, "32-byte ssid keeps all 32 bytes");
        Expect(std::strcmp(ssid, raw.c_str()) == 0, "32-byte ssid content");
    }
    {   // 33 字节必须报错，不能截断成 32 存进去。
        const std::string raw(33, 'A');
        const std::string body = "ssid=" + Encoded(raw);
        Expect(ProvParseField(body.c_str(), "ssid", ssid, sizeof(ssid)) == FieldResult::TooLong,
               "33-byte ssid rejected");
        Expect(ssid[0] == '\0', "rejected ssid leaves out empty");
    }
    {   // 满长度 64 字节密码（十六进制 PMK）同样必须完整。
        const std::string raw(64, '0');
        const std::string body = "pass=" + Encoded(raw);
        Expect(ProvParseField(body.c_str(), "pass", pass, sizeof(pass)) == FieldResult::Ok,
               "64-byte password accepted");
        Expect(std::strlen(pass) == 64, "64-byte password keeps all 64 bytes");
    }
    {
        const std::string raw(65, '0');
        const std::string body = "pass=" + Encoded(raw);
        Expect(ProvParseField(body.c_str(), "pass", pass, sizeof(pass)) == FieldResult::TooLong,
               "65-byte password rejected");
    }
    {   // 特殊字符：编码后超过旧实现的 128 字节临时缓冲，旧实现会静默丢成空密码。
        const std::string raw = std::string(48, '%');
        const std::string body = "pass=" + Encoded(raw);
        Expect(ProvParseField(body.c_str(), "pass", pass, sizeof(pass)) == FieldResult::Ok,
               "long encoded password accepted");
        Expect(std::strlen(pass) == 48, "long encoded password decoded fully");
        Expect(pass[0] == '%' && pass[47] == '%', "long encoded password content");
    }
    {   // 编码后超过 kProvRawCap 的字段必须报 TooLong，而不是丢成空。
        const std::string raw(80, '%');
        const std::string body = "pass=" + Encoded(raw);
        Expect(ProvParseField(body.c_str(), "pass", pass, sizeof(pass)) == FieldResult::TooLong,
               "oversized raw field rejected");
        Expect(pass[0] == '\0', "oversized raw field leaves out empty");
    }
    {   // 常见特殊字符往返。
        const std::string raw = "p@ss w0rd!&=#+";
        const std::string body = "ssid=Net&pass=" + Encoded(raw);
        Expect(ProvParseField(body.c_str(), "pass", pass, sizeof(pass)) == FieldResult::Ok,
               "special password accepted");
        Expect(std::strcmp(pass, raw.c_str()) == 0, "special password round-trips");
    }
    {   // SSID 里的 & 和空格。
        const std::string raw = "My & Net 5";
        const std::string body = "ssid=" + Encoded(raw);
        Expect(ProvParseField(body.c_str(), "ssid", ssid, sizeof(ssid)) == FieldResult::Ok,
               "ssid with ampersand accepted");
        Expect(std::strcmp(ssid, raw.c_str()) == 0, "ssid with ampersand round-trips");
    }
    {   // UTF-8：32 字节的中文 SSID 合法，33 字节的不合法。
        const std::string raw32 = "\xE4\xB8\xAD\xE6\x96\x87";  // 6 字节
        std::string body = "ssid=" + Encoded(raw32 + raw32 + raw32 + raw32 + raw32 + std::string(2, 'a'));
        Expect(ProvParseField(body.c_str(), "ssid", ssid, sizeof(ssid)) == FieldResult::Ok,
               "32-byte utf-8 ssid accepted");
        Expect(std::strlen(ssid) == 32, "32-byte utf-8 ssid length");
        body = "ssid=" + Encoded(raw32 + raw32 + raw32 + raw32 + raw32 + std::string(3, 'a'));
        Expect(ProvParseField(body.c_str(), "ssid", ssid, sizeof(ssid)) == FieldResult::TooLong,
               "33-byte utf-8 ssid rejected");
    }
    {   // 截断和非法转义必须报错，不能把半截字节当密码存进去。
        Expect(ProvParseField("pass=abc%4", "pass", pass, sizeof(pass)) == FieldResult::TooLong,
               "truncated escape rejected");
        Expect(ProvParseField("pass=abc%zz", "pass", pass, sizeof(pass)) == FieldResult::TooLong,
               "invalid escape rejected");
        Expect(ProvParseField("pass=abc%", "pass", pass, sizeof(pass)) == FieldResult::TooLong,
               "trailing percent rejected");
    }
    {   // 空值和缺字段。
        Expect(ProvParseField("ssid=Net&pass=", "pass", pass, sizeof(pass)) == FieldResult::Missing,
               "empty pass is Missing");
        Expect(pass[0] == '\0', "empty pass leaves out empty");
        Expect(ProvParseField("ssid=Net", "pass", pass, sizeof(pass)) == FieldResult::Missing,
               "absent pass is Missing");
        Expect(ProvParseField("", "ssid", ssid, sizeof(ssid)) == FieldResult::Missing,
               "empty body is Missing");
        Expect(ProvParseField(nullptr, "ssid", ssid, sizeof(ssid)) == FieldResult::Missing,
               "null body is Missing");
    }
    {   // 前缀相同的键不能互相误匹配：ssid_manual 不能被当成 ssid。
        const std::string body = "ssid_manual=Typed&ssid=Picked";
        Expect(ProvParseField(body.c_str(), "ssid", ssid, sizeof(ssid)) == FieldResult::Ok,
               "ssid matches its own key only");
        Expect(std::strcmp(ssid, "Picked") == 0, "ssid not confused by ssid_manual prefix");
        Expect(ProvParseField(body.c_str(), "ssid_manual", ssid, sizeof(ssid)) == FieldResult::Ok,
               "ssid_manual parses");
        Expect(std::strcmp(ssid, "Typed") == 0, "ssid_manual value");
    }
    {   // 值里带 = 不会提前结束字段。
        const std::string raw = "a=b=c";
        const std::string body = "pass=" + Encoded(raw);
        Expect(ProvParseField(body.c_str(), "pass", pass, sizeof(pass)) == FieldResult::Ok,
               "value with equals accepted");
        Expect(std::strcmp(pass, raw.c_str()) == 0, "value with equals round-trips");
    }

    if (g_fails != 0) {
        std::printf("%d failed\n", g_fails);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
