#pragma once

void wifi_start();
bool wifi_connected();
bool time_valid();
bool wifi_has_credentials();
// 停掉 STA 但不动 NVS 凭证；配网失败或用户取消时还能连回原网络。
void wifi_sta_suspend();
bool wifi_save_credentials(const char* ssid, const char* pass);