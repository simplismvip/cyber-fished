#pragma once

// ESP32-C3 只有一个射频。热点开着时扫描会跳信道，手机就搜不到 Fished-xxxx。
// 配网时先用 STA 扫描并缓存，再单独开 AP；热点起来之后不再扫描。
inline bool provision_scan_before_ap() { return true; }
inline bool provision_scan_while_ap_up() { return false; }
inline bool provision_use_apsta() { return false; }
