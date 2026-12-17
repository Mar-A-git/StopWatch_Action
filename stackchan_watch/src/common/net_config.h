// WiFi / NTP の時刻合わせの定数（どちらも無料の公開サーバー）
#pragma once

#include <stdint.h>

static constexpr const char* NTP_TZ      = "JST-9";
static constexpr const char* NTP_SERVER1 = "ntp.nict.jp";
static constexpr const char* NTP_SERVER2 = "pool.ntp.org";
static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 15000;
static constexpr uint32_t NTP_SYNC_TIMEOUT_MS     = 15000;
