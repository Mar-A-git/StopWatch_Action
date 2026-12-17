#include "net_time.h"

#include <M5Unified.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <time.h>

#include "net_config.h"
// 家の WiFi（include/secrets.h）。まだ置いていない時は、時刻合わせをしないで動く
#if __has_include("secrets.h")
#include "secrets.h"
#else
#define WIFI_SSID     "YOUR_SSID"
#define WIFI_PASSWORD "YOUR_PASSWORD"
#endif

// 最後に時刻を合わせられた日時（ログ用）。RTC_DATA_ATTR は再起動（A＋B でメニュー）でも消えない
RTC_DATA_ATTR static time_t lastSyncEpoch = 0;
static const char* lastResult = "not-tried";

// NTP で時刻が届いたら立つ。
// 「システム時刻が2025年以降か」では判定できない（M5Unified が起動時に RTC の時刻を
// システム時刻へ入れるので、NTP が届く前から2025年以降になっている）
static volatile bool ntpReceived = false;

static void onNtpSync(struct timeval* tv) {
  (void)tv;
  ntpReceived = true;
}

static bool hasCredentials() {
  return strlen(WIFI_SSID) > 0 && strcmp(WIFI_SSID, "YOUR_SSID") != 0;
}

// WiFi を切る。disconnect(true) は無線もOFFにする
static void stopWifi() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool netTimeRtcValid() {
  m5::rtc_datetime_t dt;
  return M5.Rtc.getDateTime(&dt) && dt.date.year >= 2025;
}

// NTP で取れた時刻（日本時間）を RTC へ書き込む
static void writeRtc(const struct tm& t) {
  m5::rtc_datetime_t dt;
  dt.date.year = t.tm_year + 1900;
  dt.date.month = t.tm_mon + 1;
  dt.date.date = t.tm_mday;
  dt.date.weekDay = t.tm_wday;
  dt.time.hours = t.tm_hour;
  dt.time.minutes = t.tm_min;
  dt.time.seconds = t.tm_sec;
  M5.Rtc.setDateTime(dt);
  Serial.printf("[NTP] RTC <- %04d-%02d-%02d %02d:%02d:%02d\n",
                dt.date.year, dt.date.month, dt.date.date,
                dt.time.hours, dt.time.minutes, dt.time.seconds);
}

// 1回分: WiFi につないで、NTP で時刻をもらって RTC へ書く。終わったら WiFi を切る
// 戻り値: 1 = 合わせた / 0 = 失敗
static int attemptOnce(uint32_t connectTimeoutMs) {
  Serial.printf("[WIFI] connecting to %s\n", WIFI_SSID);
  WiFi.persistent(false);  // 無線の設定を本体（フラッシュ）に残さない（このあとプレストークが LR にしても残らない）
  WiFi.mode(WIFI_STA);
  // ふつうの Wi-Fi（b/g/n）に戻す。プレストークの「遠くまで届くモード（LR だけ）」が本体に
  // 残っていると、家のルーターにつながらない（2026-12-07、status 6 のまま時間切れになった）
  esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);  // チャンネルは指定しない

  int result = 0;
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start >= connectTimeoutMs) {
      Serial.printf("[WIFI] timeout (status %d)\n", (int)WiFi.status());
      break;
    }
    delay(20);
  }
  if (result == 0 && WiFi.status() == WL_CONNECTED) {
    Serial.printf("[WIFI] connected (%s, RSSI %d)\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    // 日本時間で NTP を始める。届いたら onNtpSync が呼ばれる
    ntpReceived = false;
    sntp_set_time_sync_notification_cb(onNtpSync);
    configTzTime(NTP_TZ, NTP_SERVER1, NTP_SERVER2);
    start = millis();
    for (;;) {
      struct tm t;
      if (ntpReceived && getLocalTime(&t, 0) && t.tm_year + 1900 >= 2025) {
        writeRtc(t);
        lastSyncEpoch = mktime(&t);
        result = 1;
        break;
      }
      if (millis() - start >= NTP_SYNC_TIMEOUT_MS) {
        Serial.println("[NTP] timeout");
        break;
      }
      delay(20);
    }
    sntp_stop();
  }
  stopWifi();
  return result;
}

NetSyncResult netTimeSyncAtBoot(uint32_t connectTimeoutMs, int attempts) {
  if (!hasCredentials()) {
    Serial.println("[WIFI] include/secrets.h が未設定なので、時刻合わせはしない");
    lastResult = "no-wifi-setting";
    return NetSyncResult::NoSetting;
  }
  setenv("TZ", NTP_TZ, 1);  // mktime / localtime を日本時間で計算させる
  tzset();
  for (int i = 0; i < attempts; i++) {
    Serial.printf("[NTP] boot sync %d/%d\n", i + 1, attempts);
    const int r = attemptOnce(connectTimeoutMs);
    if (r == 1) {
      lastResult = "ok";
      return NetSyncResult::Ok;
    }
  }
  Serial.println("[NTP] gave up");
  lastResult = "failed";
  return NetSyncResult::Failed;
}

const char* netTimeStateName() { return lastResult; }

const char* netTimeLastSyncText() {
  static char buf[24];
  if (lastSyncEpoch == 0) return "never";
  struct tm t;
  localtime_r(&lastSyncEpoch, &t);
  snprintf(buf, sizeof(buf), "%02d/%02d %02d:%02d", t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
  return buf;
}
