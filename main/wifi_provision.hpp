#pragma once

#include <stdint.h>

enum class ProvState : uint8_t { Idle, Portal, Saving, Rebooting };

bool wifi_provision_start();
void wifi_provision_stop();
ProvState wifi_provision_state();
const char* wifi_provision_ap_ssid();