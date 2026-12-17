// stackchan_watch
//
// 起動時のメニューで、5つのモードから選ぶ:
//   ・プレストーク（src/ptt）。ペアにした StopWatch と声を送り合う
//   ・かめはめ波（src/kame）。左手＝親機・右手＝子機を、続けて選ぶ（2台で1組）
//   ・スタックチャン時計（src/stackchan）。顔が短針と同じに回る
//   ・Watch（src/stackchan の時計らしい版）。タッチで短針・長針・日付
//   ・ユーザー設定（src/custom）。自分のモードを作る場所（最初は空き）
// 前回選んだモードを覚えていて、ふだんはそのまま起動する。
//
// モードの切り替え:
//   ・A と B を同時に 1.5秒押す → 再起動してメニュー（電源を切らないので、時計の時刻が消えない）
//   ・A か B を押しながら電源を入れる → メニュー（電源を切ると時刻が消えるので、Wi-Fi がない所では注意）
//
// モードは起動時に1つだけ動かす（Wi-Fi の時刻合わせと ESP-NOW がぶつからないように）。
// 時刻合わせ: 電源を入れた時は必ず、モードを始める前に Wi-Fi で合わせる（どのモードでも。ダメなら残っている時刻を使う）。

#include <M5Unified.h>
#include <driver/gpio.h>

#include "common/net_time.h"
#include "custom/custom.h"
#include "kame/kame.h"
#include "menu.h"
#include "ptt/ptt.h"
#include "stackchan/stackchan.h"

static constexpr bool POWER_LED_OFF = true;  // 本体の緑の LED を消す

// A＋B 同時押しでメニューへ。各モードの長押し（2秒）より先に反応させる
static constexpr uint32_t MENU_COMBO_MS = 1500;
static constexpr int PIN_BTN_A = 2;  // 押すと LOW
static constexpr int PIN_BTN_B = 1;

static Mode mode = Mode::None;
static uint32_t bothSince = 0;

static void checkMenuCombo() {
  const bool both = gpio_get_level((gpio_num_t)PIN_BTN_A) == 0 && gpio_get_level((gpio_num_t)PIN_BTN_B) == 0;
  if (!both) {
    bothSince = 0;
    return;
  }
  const uint32_t now = millis();
  if (bothSince == 0) bothSince = now;
  if (now - bothSince >= MENU_COMBO_MS) menu::requestMenuAndRestart();
}

// ---- 起動時の時刻合わせ ----
// 電源を入れた時は、モードを始める前に必ず Wi-Fi で合わせる（どのモードでも。プレストークなど ESP-NOW を使うモードも、Wi-Fi を切ってから始めるのでぶつからない）。
// 電源を切ると時計の時刻（RTC）が消えることがある（USB につないだままだと残る）ので、残っていても合わせる。
// メニューで切り替えた時（A＋B の再起動）は合わせない（時刻が消えていたら、電源を入れ直せばよい）。
// 1日でほとんどずれないので、その後の定期的な時刻合わせはしない。
// 外など Wi-Fi がない所では、2回失敗したらあきらめて、残っている時刻を使う
static constexpr uint32_t BOOT_SYNC_CONNECT_MS = 10000;  // 1回分で、WiFi につながるまで待つ時間
static constexpr int      BOOT_SYNC_ATTEMPTS   = 2;      // 失敗したらもう一度。2回ダメならあきらめる
static constexpr uint32_t BOOT_SYNC_RESULT_MS  = 1000;  // 結果を見せる時間

static void bootSyncScreen(const char* line1, const char* line2, uint16_t color) {
  const int cx = M5.Display.width() / 2 + 1, cy = M5.Display.height() / 2;
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextDatum(middle_center);
  M5.Display.setFont(&fonts::lgfxJapanGothic_28);
  M5.Display.setTextColor(color);
  M5.Display.drawString(line1, cx, cy - 20);
  M5.Display.setFont(&fonts::lgfxJapanGothic_20);
  M5.Display.setTextColor(M5.Display.color565(0x90, 0x90, 0x90));
  M5.Display.drawString(line2, cx, cy + 24);
}

static void syncTimeAtBoot() {
  bootSyncScreen("時刻合わせ中…", "", TFT_WHITE);
  const NetSyncResult r = netTimeSyncAtBoot(BOOT_SYNC_CONNECT_MS, BOOT_SYNC_ATTEMPTS);
  char buf[32];
  switch (r) {
    case NetSyncResult::Ok: {
      m5::rtc_datetime_t dt;
      M5.Rtc.getDateTime(&dt);
      snprintf(buf, sizeof(buf), "%d/%d  %d:%02d", dt.date.month, dt.date.date, dt.time.hours, dt.time.minutes);
      bootSyncScreen("時刻を合わせました", buf, M5.Display.color565(0x40, 0xD8, 0xFF));
      break;
    }
    case NetSyncResult::Failed:
      // 2回ダメでも、時計に時刻が残っていれば、それを使う
      bootSyncScreen("時刻を合わせられませんでした",
                     netTimeRtcValid() ? "残っている時刻を使います" : "Wi-Fi につながらない",
                     M5.Display.color565(0xFF, 0xCC, 0x00));
      break;
    case NetSyncResult::NoSetting:
      return;  // Wi-Fi の設定がない（secrets.h なし）時は、何も出さない
  }
  delay(BOOT_SYNC_RESULT_MS);
  M5.Display.fillScreen(TFT_BLACK);
}

void setup() {
  auto cfg = M5.config();
  cfg.serial_baudrate = 115200;
  M5.begin(cfg);
  M5.Display.fillScreen(TFT_BLACK);
  if (POWER_LED_OFF && M5.Power.getType() == m5::Power_Class::pmic_m5pm1) {
    M5.Power.M5pm1.setLedEnLevel(false);
  }

  mode = menu::chooseAtBoot();

  // 電源を入れた時か、メニューでの切り替え（A＋B の再起動）か。
  // A＋B の時に保存する印（menu_once）と、再起動の理由（ソフトの再起動）の、どちらかで見分ける
  const int reason = (int)esp_reset_reason();
  const bool softRestart = menu::cameFromMenuCombo() || reason == ESP_RST_SW;
  {
    // 起動した時の RTC の時刻（電源を切って時刻が消えたか、を確かめる用）
    m5::rtc_datetime_t dt;
    const bool ok = M5.Rtc.getDateTime(&dt);
    Serial.printf("[RTC] boot (%s, reason %d) %s %04d-%02d-%02d %02d:%02d:%02d (%s)\n",
                  softRestart ? "menu restart" : "power on", reason, ok ? "read" : "READ FAILED",
                  dt.date.year, dt.date.month, dt.date.date, dt.time.hours, dt.time.minutes, dt.time.seconds,
                  netTimeRtcValid() ? "valid" : "lost");
  }

  // 電源を入れた時は、必ず Wi-Fi で時刻を合わせる（時刻が残っていても。残らないことがあったので）。
  // メニューで切り替えた時は合わせない（時刻が消えていたら、電源を入れ直せばよい）
  if (!softRestart) syncTimeAtBoot();
  switch (mode) {
    case Mode::Custom:     custom::begin(); break;
    case Mode::StackChan:  stackchan::begin(); break;
    case Mode::Watch:      stackchan::begin(true); break;
    case Mode::KameParent: kame::begin(true); break;
    case Mode::KameChild:  kame::begin(false); break;
    case Mode::Ptt:        ptt::begin(); break;
    default: break;
  }
}

void loop() {
  checkMenuCombo();
  switch (mode) {
    case Mode::Custom:     custom::loop(); break;
    case Mode::StackChan:
    case Mode::Watch:      stackchan::loop(); break;
    case Mode::KameParent:
    case Mode::KameChild:  kame::loop(); break;
    case Mode::Ptt:        ptt::loop(); break;
    default: delay(100); break;
  }
}
