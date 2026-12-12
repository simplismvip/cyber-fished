#pragma once

void wifi_start();
bool wifi_connected();
bool time_valid();
bool wifi_has_credentials();
void wifi_clear_credentials();
bool wifi_save_credentials(const char* ssid, const char* pass);