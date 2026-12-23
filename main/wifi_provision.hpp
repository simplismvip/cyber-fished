#pragma once

#include <stdint.h>

enum class ProvState : uint8_t { Idle, Scanning, Portal, Connecting, Rebooting };

// 只置状态：扫描要阻塞几秒，真正的开热点留给 wifi_provision_poll()，
// 这样「扫描中…」能先画一帧。
bool wifi_provision_start();
void wifi_provision_stop();
// 主循环每帧调用。扫描、停服务、切射频、试连都只在这里做，
// httpd 任务只负责收表单和置待处理标志，避免两个任务抢生命周期。
void wifi_provision_poll();
ProvState wifi_provision_state();
const char* wifi_provision_ap_ssid();
// 上一次试连失败，屏幕上要提示。
bool wifi_provision_last_failed();
