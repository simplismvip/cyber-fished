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
bool wifi_save_credentials(const char* ssid, const char* pass);