#pragma once

#include <stddef.h>

void wifi_start();
bool wifi_connected();
// 已拿到地址时写入 buf 并返回 true。还在连接或已断开时返回 false。
bool wifi_ip(char* buf, size_t len);
bool time_valid();
bool wifi_has_credentials();
// 停掉 STA 但不动 NVS 凭证；配网失败或用户取消时还能连回原网络。
void wifi_sta_suspend();
// 配网期间禁止 STA 自动重连，避免扫描失败，也避免热点还开着时又连回家用网。
void wifi_sta_hold(bool hold);
bool wifi_save_credentials(const char* ssid, const char* pass);
// 用给定凭证试连一次，不写 NVS。只有本次连接自己拿到 IP 才返回 true。
// 配网靠它先验证再落盘：试连失败时旧凭证原样保留，设备还能连回原网络。
bool wifi_try_connect(const char* ssid, const char* pass, int timeout_ms);
