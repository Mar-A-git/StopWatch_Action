#include "menu.h"

#include "custom/custom.h"

#include <M5Unified.h>
#include <Preferences.h>

namespace menu {

static bool fromMenuCombo = false;  // A＋B 同時押しの再起動で起動したか
bool cameFromMenuCombo() { return fromMenuCombo; }

namespace {

constexpr int ITEM_N = 5;
// 並び: 上の段 プレストーク・Watch・かめはめ波、下の段 スタックチャン・ユーザー設定
// （長い名前が隣どうしでくっつかないように、短い Watch を間に置く）
// かめはめ波は 1 つにまとめて、選んだ後に左手・右手を選ぶ（KameParent を代表にする）
// ユーザー設定は「自分のモード」の場所。アイコンと名前は src/custom/custom.cpp で決める
const Mode ITEMS[ITEM_N] = {Mode::Ptt, Mode::Watch, Mode::KameParent, Mode::StackChan, Mode::Custom};
const char* const LABELS[ITEM_N] = {"プレストーク", "Watch", "かめはめ波", "スタックチャン", nullptr};

// 上に3つ・下に2つ並べたアイコンの中心（466×466 の丸い画面）。約10.5ドットで1mm
// タイトル以外は、OFFSET_Y だけ上へずらす（下の案内が見切れていたので約1mm）
constexpr int OFFSET_Y = -10;
constexpr int ICON_R = 44;
const int IX[ITEM_N] = {103, 233, 363, 153, 313};
const int IY[ITEM_N] = {175 + OFFSET_Y, 175 + OFFSET_Y, 175 + OFFSET_Y, 315 + OFFSET_Y, 315 + OFFSET_Y};
constexpr int LABEL_DY = ICON_R + 16;

M5Canvas spr(&M5.Display);
int CX = 234;

void drawStackChan(int x, int y) {
  // 黒い顔に白い目と口（スタックチャン）
  spr.fillCircle(x, y, ICON_R - 6, spr.color565(0x20, 0x20, 0x24));
  spr.drawCircle(x, y, ICON_R - 6, spr.color565(0x70, 0x70, 0x70));
  spr.fillCircle(x - 18, y - 6, 4, TFT_WHITE);
  spr.fillCircle(x + 18, y - 6, 4, TFT_WHITE);
  spr.fillRect(x - 12, y + 12, 24, 3, TFT_WHITE);
}

void drawWatch(int x, int y) {
  // 黒い文字盤に目盛と、水色の LED の線（Watch）。真ん中にスタックチャンの目と口
  const int r = ICON_R - 6;
  spr.fillCircle(x, y, r, spr.color565(0x20, 0x20, 0x24));
  spr.drawCircle(x, y, r, spr.color565(0x70, 0x70, 0x70));
  const uint16_t led = spr.color565(0x40, 0xD8, 0xFF);
  for (int i = 0; i < 12; i++) {
    const float a = i * 30.0f * (float)M_PI / 180.0f;
    const int len = (i % 3 == 0) ? 7 : 4;
    const uint16_t c = (i <= 4) ? led : spr.color565(0xA0, 0xA0, 0xA8);
    spr.drawWideLine(x + sinf(a) * (r - 3), y - cosf(a) * (r - 3), x + sinf(a) * (r - 3 - len),
                     y - cosf(a) * (r - 3 - len), 1.2f, c);
  }
  spr.fillArc(x, y, r - 14, r - 11, 270, 270 + 130, led);
  spr.fillCircle(x - 11, y - 3, 3, TFT_WHITE);
  spr.fillCircle(x + 11, y - 3, 3, TFT_WHITE);
  spr.fillRect(x - 5, y + 6, 10, 12, TFT_WHITE);
}

void drawKame(int x, int y, const char* side) {
  // オレンジ → 黄 → 白 の光の玉
  const int r = ICON_R - 6;
  for (int i = r; i > 0; i -= 2) {
    const float t = (float)i / r;  // 1 が外側
    uint8_t R = 255, G, B;
    if (t > 0.5f) {  // 外側: オレンジ → 黄
      G = (uint8_t)(0xE0 - (0xE0 - 0x8C) * (t - 0.5f) * 2);
      B = (uint8_t)(0x40 * (1 - (t - 0.5f) * 2));
    } else {  // 内側: 黄 → 白
      G = (uint8_t)(0xE0 + (0xFF - 0xE0) * (1 - t * 2));
      B = (uint8_t)(0x40 + (0xFF - 0x40) * (1 - t * 2));
    }
    spr.fillCircle(x, y, i, spr.color565(R, G, B));
  }
  spr.setFont(&fonts::lgfxJapanGothic_36);
  spr.setTextDatum(middle_center);
  spr.setTextColor(spr.color565(0x60, 0x30, 0x00));
  spr.drawString(side, x, y + 2);
}

void drawPtt(int x, int y) {
  // 紫の丸に、白いマイク（プレストーク）
  spr.fillCircle(x, y, ICON_R - 6, spr.color565(0x8E, 0x5C, 0xF7));
  spr.fillRoundRect(x - 9, y - 26, 18, 30, 9, TFT_WHITE);
  for (int i = 0; i < 3; i++) spr.drawArc(x, y - 6, 17 - i, 17 - i, 0, 180, TFT_WHITE);
  spr.fillRect(x - 2, y + 11, 4, 9, TFT_WHITE);
  spr.fillRect(x - 10, y + 19, 20, 3, TFT_WHITE);
}

int kameSide(Mode m) { return m == Mode::KameChild ? 1 : 0; }

void draw(int selected) {
  spr.fillScreen(TFT_BLACK);
  spr.setTextDatum(middle_center);
  spr.setFont(&fonts::lgfxJapanGothic_28);
  spr.setTextColor(TFT_WHITE);
  spr.drawString("モードをえらぶ", CX, 70);

  for (int i = 0; i < ITEM_N; i++) {
    switch (ITEMS[i]) {
      case Mode::Custom:     custom::drawIcon(spr, IX[i], IY[i], ICON_R - 6); break;
      case Mode::StackChan:  drawStackChan(IX[i], IY[i]); break;
      case Mode::KameParent: drawKame(IX[i], IY[i], ""); break;
      case Mode::Ptt:        drawPtt(IX[i], IY[i]); break;
      case Mode::Watch:      drawWatch(IX[i], IY[i]); break;
      default: break;
    }
    if (i == selected) {
      for (int k = 0; k < 4; k++) spr.drawCircle(IX[i], IY[i], ICON_R + k, spr.color565(0x40, 0xD8, 0xFF));
    }
    spr.setFont(&fonts::lgfxJapanGothic_20);
    spr.setTextColor(i == selected ? spr.color565(0x40, 0xD8, 0xFF) : TFT_WHITE);
    spr.drawString(ITEMS[i] == Mode::Custom ? custom::label() : LABELS[i], IX[i], IY[i] + LABEL_DY);
  }

  spr.setFont(&fonts::lgfxJapanGothic_16);
  spr.setTextColor(spr.color565(0x90, 0x90, 0x90));
  spr.drawString("タッチで選ぶ（A:次へ B:決定）", CX, 428 + OFFSET_Y);
  spr.pushSprite(0, 0);
}

int hitTest(int x, int y) {
  for (int i = 0; i < ITEM_N; i++) {
    const int dx = x - IX[i], dy = y - IY[i];
    if (dx * dx + dy * dy <= (ICON_R + 16) * (ICON_R + 16)) return i;
  }
  return -1;
}

// かめはめ波: 左手（親機）か右手（子機）かを選ぶ。2台で1組（片方を左、もう片方を右にする）
constexpr int SIDE_R = 70;
const int SX[2] = {143, 323};
constexpr int SY = 230;

void drawSide(int selected) {
  spr.fillScreen(TFT_BLACK);
  spr.setTextDatum(middle_center);
  spr.setFont(&fonts::lgfxJapanGothic_28);
  spr.setTextColor(TFT_WHITE);
  spr.drawString("かめはめ波", CX, 80);
  spr.setFont(&fonts::lgfxJapanGothic_20);
  spr.setTextColor(spr.color565(0xC0, 0xC0, 0xC0));
  spr.drawString("どちらの手に付ける？", CX, 115);
  const char* sides[2] = {"左", "右"};
  const char* names[2] = {"左手（親機）", "右手（子機）"};
  for (int i = 0; i < 2; i++) {
    // 大きな光の玉（drawKame は ICON_R の大きさなので、ここでは拡大版を描く）
    for (int r = SIDE_R - 6; r > 0; r -= 2) {
      const float t = (float)r / (SIDE_R - 6);
      uint8_t G, B;
      if (t > 0.5f) { G = (uint8_t)(0xE0 - (0xE0 - 0x8C) * (t - 0.5f) * 2); B = (uint8_t)(0x40 * (1 - (t - 0.5f) * 2)); }
      else { G = (uint8_t)(0xE0 + (0xFF - 0xE0) * (1 - t * 2)); B = (uint8_t)(0x40 + (0xFF - 0x40) * (1 - t * 2)); }
      spr.fillCircle(SX[i], SY, r, spr.color565(255, G, B));
    }
    spr.setFont(&fonts::lgfxJapanGothic_40);
    spr.setTextColor(spr.color565(0x60, 0x30, 0x00));
    spr.drawString(sides[i], SX[i], SY + 2);
    if (i == selected) {
      for (int k = 0; k < 4; k++) spr.drawCircle(SX[i], SY, SIDE_R + k, spr.color565(0x40, 0xD8, 0xFF));
    }
    spr.setFont(&fonts::lgfxJapanGothic_20);
    spr.setTextColor(i == selected ? spr.color565(0x40, 0xD8, 0xFF) : TFT_WHITE);
    spr.drawString(names[i], SX[i], SY + SIDE_R + 22);
  }
  spr.setFont(&fonts::lgfxJapanGothic_16);
  spr.setTextColor(spr.color565(0x90, 0x90, 0x90));
  spr.drawString("タッチで選ぶ（A:次へ B:決定）", CX, 418);
  spr.pushSprite(0, 0);
}

Mode chooseSide(Mode current) {
  int sel = kameSide(current);
  drawSide(sel);
  for (;;) {
    M5.update();
    if (M5.BtnA.wasClicked()) {
      sel ^= 1;
      drawSide(sel);
    }
    if (M5.BtnB.wasClicked()) break;
    if (M5.Touch.getCount() > 0) {
      const auto d = M5.Touch.getDetail(0);
      if (d.wasClicked()) {
        int hit = -1;
        for (int i = 0; i < 2; i++) {
          const int dx = d.x - SX[i], dy = d.y - SY;
          if (dx * dx + dy * dy <= (SIDE_R + 16) * (SIDE_R + 16)) hit = i;
        }
        if (hit >= 0) {
          sel = hit;
          drawSide(sel);
          delay(250);
          break;
        }
      }
    }
    delay(10);
  }
  return sel == 0 ? Mode::KameParent : Mode::KameChild;
}

Mode runMenu(Mode current) {
  CX = M5.Display.width() / 2 + 1;
  spr.setPsram(true);
  spr.setColorDepth(16);
  spr.createSprite(M5.Display.width(), M5.Display.height());

  int sel = 0;
  const Mode cur = current == Mode::KameChild ? Mode::KameParent : current;  // かめはめ波は1つにまとめている
  for (int i = 0; i < ITEM_N; i++) if (ITEMS[i] == cur) sel = i;
  draw(sel);

  // 電源を入れる時に押していたボタンを離すまで待つ（そのまま「決定」にならないように）
  while (M5.BtnA.isPressed() || M5.BtnB.isPressed()) {
    M5.update();
    delay(10);
  }

  for (;;) {
    M5.update();
    if (M5.BtnA.wasClicked()) {
      sel = (sel + 1) % ITEM_N;
      draw(sel);
    }
    if (M5.BtnB.wasClicked()) break;
    if (M5.Touch.getCount() > 0) {
      const auto d = M5.Touch.getDetail(0);
      if (d.wasClicked()) {
        const int hit = hitTest(d.x, d.y);
        if (hit >= 0) {
          sel = hit;
          draw(sel);
          delay(250);  // 選んだことが見えるように少しだけ待つ
          break;
        }
      }
    }
    delay(10);
  }

  Mode chosen = ITEMS[sel];
  if (chosen == Mode::KameParent) chosen = chooseSide(current);
  spr.deleteSprite();
  M5.Display.fillScreen(TFT_BLACK);
  return chosen;
}

}  // namespace

const char* modeName(Mode m) {
  switch (m) {
    case Mode::Custom:     return "custom";
    case Mode::StackChan:  return "stackchan";
    case Mode::KameParent: return "kamehameha (parent)";
    case Mode::KameChild:  return "kamehameha (child)";
    case Mode::Ptt:        return "push-to-talk";
    case Mode::Watch:      return "watch";
    default:               return "none";
  }
}

Mode chooseAtBoot() {
  Preferences prefs;
  prefs.begin("master", false);
  Mode saved = (Mode)prefs.getUChar("mode", 0);
  const bool valid = saved == Mode::Ptt || saved == Mode::KameParent || saved == Mode::KameChild ||
                     saved == Mode::Watch || saved == Mode::StackChan || saved == Mode::Custom;

  // 電源を入れた時にボタンを押していたか（少しの間、何度か見る）
  bool held = false;
  for (int i = 0; i < 10; i++) {
    M5.update();
    if (M5.BtnA.isPressed() || M5.BtnB.isPressed()) held = true;
    delay(20);
  }

  // A＋B 同時押しで再起動した時は、メニューを出す（requestMenuAndRestart が立てた印）
  const bool requested = prefs.getBool("menu_once", false);
  if (requested) prefs.putBool("menu_once", false);
  fromMenuCombo = requested;

  if (valid && !held && !requested) {
    prefs.end();
    Serial.printf("[MENU] start saved mode: %s\n", modeName(saved));
    return saved;
  }

  Serial.printf("[MENU] show menu (%s)\n",
                requested ? "A+B" : (held ? "button held at boot" : "no saved mode"));
  const Mode m = runMenu(valid ? saved : Mode::Ptt);
  prefs.putUChar("mode", (uint8_t)m);
  prefs.end();
  Serial.printf("[MENU] selected: %s\n", modeName(m));
  return m;
}

void requestMenuAndRestart() {
  Preferences prefs;
  prefs.begin("master", false);
  prefs.putBool("menu_once", true);
  prefs.end();

  // 再起動する前に、画面に一言出す（音と振動は止める）
  M5.Speaker.stop();
  M5.Power.setVibration(0);
  M5.Display.wakeup();
  M5.Display.setBrightness(128);
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setFont(&fonts::FreeSansBold24pt7b);
  M5.Display.setTextDatum(middle_center);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.drawString("MENU", M5.Display.width() / 2 + 1, M5.Display.height() / 2);
  Serial.println("[MENU] A+B -> restart to menu (RTC keeps the time)");
  Serial.flush();
  delay(600);
  esp_restart();
}

}  // namespace menu
