// プレストーク（2台で声を送り合う）
// メニューのモードの1つとして動かす（ptt::begin / ptt::loop）
//
//   ・B を押している間、マイクの声を ESP-NOW で相手に送る（2台とも同じものを書き込む）
//   ・相手の声が届くと、ブルッと震えてスピーカーから出る。相手が話している間は、自分の B は効かない
//   ・A: 聞く音量を切り替える（ふつう → 大 → 小）
//   ・A 長押し: ペアリング（2台とも A を長押しすると、お互いを覚える。電源を切っても忘れない）
//     ペアになった相手とだけ話す。声には鍵をかける（ほかの StopWatch には聞こえない）
//
// 声の流れ:
//   マイク（16kHz・16ビット）→ 25ms ずつ（400 個）→ ADPCM で 1/4 に縮める（200 バイト）→ ESP-NOW で送る（1秒 40 回）
//   → 相手が戻す → 3つ（75ms）たまったらスピーカーへ。電波の揺れで届く間隔がばらついても、途切れにくくする
//
// StopWatch はマイクとスピーカーが同じクロックの線を使うので、同時には使えない。
// 話す間だけマイクにし、離したらスピーカーに戻す。

#include <M5Unified.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <math.h>
#include <Preferences.h>

#include "ptt.h"

#include "adpcm.h"
#include "stackchan/face.h"

namespace ptt {
namespace {

// ---------------- 設定 ----------------
constexpr uint32_t RATE   = 16000;
constexpr size_t   FRAME  = 400;           // 1つの合図に入れる音の数（25ms）
constexpr size_t   CODED  = FRAME / 2;     // ADPCM にした大きさ（200 バイト）
constexpr uint8_t  WIFI_CHANNEL = 1;
constexpr int8_t   TX_POWER = 84;          // 21dBm（かめはめ波と同じ）
constexpr uint32_t MAGIC = 0x31545450;     // "PTT1"
constexpr int      PREBUFFER = 3;          // これだけたまったら再生を始める（75ms）
constexpr uint32_t RX_TIMEOUT_MS = 400;    // 終わりの合図が来なくても、これだけ途切れたら受信をやめる
constexpr int      END_REPEAT = 3;         // 「話し終わり」の合図を送る回数
constexpr uint32_t PING_MAGIC = 0x31474E50;  // "PNG1"（待っている間に送る、電波の確認用の小さな合図）
constexpr uint32_t PING_MS = 200;           // 1秒に 5 回
constexpr uint32_t LOST_MS = 700;           // これだけ何も届かなければ「届かない」（Ping 3 回分）

// ペアリング
constexpr uint32_t PAIR_MAGIC = 0x31524150;   // "PAR1"
constexpr uint32_t PAIR_TIMEOUT_MS = 30000;   // 30 秒で相手が見つからなければやめる
constexpr uint32_t PAIR_SEND_MS = 100;        // ペアリング中は 0.1 秒ごとに名乗る
constexpr uint32_t PAIR_LINGER_MS = 1500;     // 決まった後も少し名乗り続ける（相手にも「決まった」を届けるため）
constexpr uint32_t PAIR_HOLD_MS = 1500;       // A をこれだけ押し続けるとペアリング
// 鍵の元（全部の試作で同じ）。本当の鍵は、ペアリングの時に2台が出し合った乱数から作る（LMK）
const uint8_t PMK[16] = {'S', 'W', '5', '-', 'P', 'T', 'T', '-', 'p', 'm', 'k', '-', '2', '0', '2', '6'};

// マイクの倍率（ライブラリの Mic の magnification。録った音をソフトで何倍にするか）。
// 初期値は 16 倍で、試作1・2では毎回音が上限（ピーク 32752）に届いていた。
// チップ（ES8311）の増幅はライブラリの設定のまま。画面をタッチすると倍率が切り替わる（聞き比べて決める）
constexpr uint8_t  MIC_MAGS[] = {2, 4, 8, 16};
int micMagIdx = 1;  // 4 倍から

// 電波の送り方: 遠くまで届くモード 500kbps に決めた（家の中の試験で、ふつう・250k より良かった）
//   0 = ふつう（1Mbps）、1 = 遠く 500kbps、2 = 遠く 250kbps。2台とも同じにしないと話せない
constexpr int radioMode = 1;

// 画面に出す顔はスタックチャンだけ。Ping に番号を入れて送る（10 = スタックチャン。顔を増やしたい時のための場所）
constexpr uint8_t CHARA_STACKCHAN = 10;
// 顔の大きさと場所
constexpr int FACE_SPR = 260;   // 顔を描く小さな画面（顔だけ描き直せば速い）
constexpr int FACE_DY = -5;     // 顔の中心を画面の中心からずらす量
// 口パク
float    mouthOpen = 0;         // 0〜1（なめらかにしたもの）
float    mouthTarget = 0;
uint32_t blinkUntil = 0, nextBlinkMs = 3000;
uint32_t lastFaceMs = 0;
constexpr int MOUTH_QUIET = 400;   // 平均がこれより小さければ口を閉じる
constexpr int MOUTH_FULL = 4000;   // 平均が MOUTH_QUIET よりこれだけ大きければ、口がいちばん開く

constexpr uint8_t  VOLUMES[] = {200, 255, 120};
constexpr const char* VOLUME_NAMES[] = {"ふつう", "大", "小"};

// 色
constexpr uint32_t COL_TX = 0xFF4040;
constexpr uint32_t COL_RX = 0x40D8FF;
constexpr uint32_t COL_SUB = 0x909090;

const uint8_t BROADCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

struct __attribute__((packed)) Packet {
  uint32_t magic;
  uint16_t seq;
  uint8_t  flags;      // 1 = 話し始め、2 = 話し終わり
  int16_t  predicted;  // この合図の最初の ADPCM の状態（抜けても次の合図から戻せるように）
  uint8_t  index;
  uint8_t  data[CODED];
};
static_assert(sizeof(Packet) <= 250, "ESP-NOW の1回は 250 バイトまで");
constexpr uint8_t FLAG_START = 1, FLAG_END = 2;

// ---------------- 状態 ----------------
enum class State { Idle, Talking, Listening, Pairing };
State state = State::Idle;

M5Canvas spr(&M5.Display);
M5Canvas faceSpr(&M5.Display);
int CX = 234, CY = 233;
int volIdx = 0;
char myId[8] = "";

QueueHandle_t rxQueue;

// 送る側
constexpr int MIC_RING = 4;
int16_t*  micRing[MIC_RING];
uint32_t  micQueued = 0;     // 録音を頼んだ数
uint16_t  txSeq = 0;
adpcm::State txState;
uint32_t  txCount = 0;
int       txPeak = 0;
int       txRms = 0;
double    txSumSq = 0;
uint32_t  txSumN = 0;

// 聞く側
constexpr int PCM_RING = 16;
int16_t*  pcmRing[PCM_RING];
int       pcmWrite = 0;
int       pcmLevel[PCM_RING];   // それぞれの音の大きさ（口パク用）
int       playFifo[PCM_RING];
int       fifoHead = 0, fifoCount = 0;
bool      playing = false;
bool      rxEnding = false;
uint32_t  lastRxMs = 0;
uint16_t  rxNextSeq = 0;
uint32_t  rxCount = 0, rxLost = 0;
uint32_t  vibOffMs = 0;

// 受信レベル（RSSI）と、届いた割合
struct __attribute__((packed)) Ping {
  uint32_t magic;
  uint16_t seq;
  uint8_t  chara;   // 送り主の顔の番号（いまは使っていない）
};
struct RxItem {
  Packet  p;       // 声の合図（Ping の時は先頭だけ使う）
  uint8_t len;
  int8_t  rssi;
  uint8_t mac[6];  // 送り主
};
volatile int8_t lastFrameRssi = 0;   // いちばん最後に受けた ESP-NOW の電波の強さ
volatile uint8_t lastFrameMac[6];    // その送り主（ほかの ESP32 の電波と混ざらないように）
// 切れた時の記録（シリアルに出す）
bool      pingSeen = false;
uint16_t  pingNextSeq = 0;
uint32_t  pingLastMs = 0;
int       pingLastRssi = 0;
uint32_t  pingMissedTotal = 0;
int       rssiNow = 0;               // 画面に出す値（なめらかにしたもの）
int       rssiMin = 0;               // 届いた中で一番弱かった値
uint32_t  lastHeardMs = 0;           // 相手から最後に何か届いた時刻
uint32_t  heardThisSec = 0;          // この1秒に届いた Ping の数
int       pingRate = -1;             // 前の1秒に届いた割合（%）。-1 = まだ
uint32_t  rateWindowMs = 0;
uint16_t  pingSeq = 0;
uint32_t  lastPingTxMs = 0;
uint32_t  lastIdleDrawMs = 0;

// ペア
struct __attribute__((packed)) PairPkt {
  uint32_t magic;
  uint8_t  nonce[16];   // この時計が出す乱数（2台分を混ぜて鍵にする）
  uint8_t  got;         // 1 = 相手を見つけた
  uint8_t  gotMac[6];   // 見つけた相手（自分のことだと分かれば、相手も見つけてくれている）
};
uint8_t   myMac[6];
bool      paired = false;
uint8_t   partnerMac[6];
uint8_t   partnerKey[16];
char      partnerId[8] = "";
// ペアリング中
uint8_t   pairNonce[16];
bool      pairHasCand = false;
uint8_t   pairCandMac[6];
uint8_t   pairCandNonce[16];
uint32_t  pairStartMs = 0;
uint32_t  pairLastSendMs = 0;
uint32_t  pairDoneMs = 0;        // 決まった時刻（0 = まだ）
const char* pairMsg = "";        // 画面に出すひとこと
bool      pairHoldUsed = false;  // 長押しでペアリングを始めたら、A を離すまで次の長押しは数えない

// ---------------- 無線 ----------------
// ESP-NOW の受け取りでは電波の強さが分からないので、「全部の電波を見る」モードで、
// ESP-NOW の合図（管理フレームの Action、Espressif の印 18:FE:34）の強さだけを覚えておく
void onPromisc(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT) return;
  const wifi_promiscuous_pkt_t* pkt = (const wifi_promiscuous_pkt_t*)buf;
  const uint8_t* f = pkt->payload;
  if (pkt->rx_ctrl.sig_len < 30) return;
  if (f[0] != 0xD0) return;  // Action（鍵をかけた合図は中身が読めないので、送り主だけで相手か決める）
  memcpy((void*)lastFrameMac, f + 10, 6);
  lastFrameRssi = pkt->rx_ctrl.rssi;
}

void onRecv(const uint8_t* mac, const uint8_t* data, int len) {
  if (len < 4) return;
  uint32_t magic;
  memcpy(&magic, data, 4);
  RxItem it;
  const bool fromPartner = paired && memcmp(mac, partnerMac, 6) == 0;
  if (magic == MAGIC && len == sizeof(Packet) && fromPartner) {
    memcpy(&it.p, data, sizeof(Packet));
  } else if (magic == PING_MAGIC && len == sizeof(Ping) && fromPartner) {
    memcpy(&it.p, data, sizeof(Ping));
  } else if (magic == PAIR_MAGIC && len == sizeof(PairPkt) && state == State::Pairing) {
    memcpy(&it.p, data, sizeof(PairPkt));
  } else {
    return;  // ペアの相手でなければ聞かない
  }
  it.len = (uint8_t)len;
  memcpy(it.mac, mac, 6);
  it.rssi = memcmp((const void*)lastFrameMac, mac, 6) == 0 ? lastFrameRssi : 0;
  xQueueSend(rxQueue, &it, 0);
}

void noteRssi(int rssi, uint32_t now) {
  if (rssi == 0) return;
  rssiNow = (lastHeardMs == 0 || now - lastHeardMs > LOST_MS) ? rssi : (rssiNow * 3 + rssi) / 4;
  if (rssiMin == 0 || rssi < rssiMin) rssiMin = rssi;
  lastHeardMs = now;
}

void sendPing() {
  if (!paired) return;
  Ping g{PING_MAGIC, pingSeq++, CHARA_STACKCHAN};
  esp_now_send(partnerMac, reinterpret_cast<const uint8_t*>(&g), sizeof(g));
}

// ペアの相手を ESP-NOW に登録する（鍵つき・相手だけに送る）
void addPartnerPeer() {
  if (esp_now_is_peer_exist(partnerMac)) esp_now_del_peer(partnerMac);
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, partnerMac, 6);
  peer.channel = 0;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = true;
  memcpy(peer.lmk, partnerKey, 16);
  const esp_err_t e = esp_now_add_peer(&peer);
  snprintf(partnerId, sizeof(partnerId), "%02X%02X", partnerMac[4], partnerMac[5]);
  Serial.printf("[PAIR] partner %s  add_peer=%d\n", partnerId, (int)e);
}

void loadPair() {
  Preferences pref;
  pref.begin("ptt", true);
  paired = pref.getBytes("peer", partnerMac, 6) == 6 && pref.getBytes("key", partnerKey, 16) == 16;
  pref.end();
}

void savePair() {
  Preferences pref;
  pref.begin("ptt", false);
  pref.putBytes("peer", partnerMac, 6);
  pref.putBytes("key", partnerKey, 16);
  pref.end();
}

void setupRadio() {
  // Wi-Fi の出来事を全部シリアルに出す（裏でルーターを探したり、つなごうとしていないかを見る）
  WiFi.onEvent([](arduino_event_id_t e, arduino_event_info_t) { Serial.printf("[WIFI] event %d  t=%lu\n", (int)e, millis()); });
  // 無線の設定を本体（フラッシュ）に残さない。残ると、あとで他のモードが家の Wi-Fi につなげなくなる
  // （遠くまで届くモード LR だけ、が残って、時刻合わせが失敗した。2026-12-07）
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(WIFI_CHANNEL, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
  if (esp_now_init() != ESP_OK) Serial.println("[PTT] esp_now_init FAILED");
  esp_now_set_pmk(PMK);
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, BROADCAST, 6);
  peer.channel = 0;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
  esp_wifi_set_max_tx_power(TX_POWER);
  // 遠くまで届くモード（Espressif だけの方式。速さを落とす代わりに、弱い電波でも受け取れる）
  if (radioMode > 0) {
    esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_LR);
    esp_wifi_config_espnow_rate(WIFI_IF_STA, radioMode == 1 ? WIFI_PHY_RATE_LORA_500K : WIFI_PHY_RATE_LORA_250K);
  }
  // 電波の強さを見るため（ESP-NOW の受け取りはそのまま動く）
  wifi_promiscuous_filter_t filt{};
  filt.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT;
  esp_wifi_set_promiscuous_filter(&filt);
  esp_wifi_set_promiscuous_rx_cb(onPromisc);
  esp_wifi_set_promiscuous(true);
  esp_wifi_get_mac(WIFI_IF_STA, myMac);
  snprintf(myId, sizeof(myId), "%02X%02X", myMac[4], myMac[5]);
  if (paired) addPartnerPeer();
  Serial.printf("[PTT] ready  id=%s  ch=%u  radio=%d  paired=%d\n", myId, WIFI_CHANNEL, radioMode, (int)paired);
}

void sendFrame(const int16_t* pcm, uint8_t flags) {
  Packet p{};
  p.magic = MAGIC;
  p.seq = txSeq++;
  p.flags = flags;
  p.predicted = txState.predicted;
  p.index = txState.index;
  if (pcm) adpcm::encode(pcm, FRAME, p.data, txState);
  esp_now_send(partnerMac, reinterpret_cast<const uint8_t*>(&p), sizeof(p));
  txCount++;
}

// ---------------- 画面 ----------------
void drawPairing() {
  char line[64];
  spr.fillCircle(CX, CY - 50, 100, (uint32_t)(pairDoneMs ? 0x34C759 : 0x8E5CF7));
  spr.setTextColor(TFT_WHITE);
  spr.setFont(&fonts::lgfxJapanGothic_28);
  spr.drawString(pairDoneMs ? "ペア完了" : "ペアリング中", CX, CY - 70);
  spr.setFont(&fonts::lgfxJapanGothic_20);
  if (pairHasCand) {
    snprintf(line, sizeof(line), "相手 ID %02X%02X", pairCandMac[4], pairCandMac[5]);
    spr.drawString(line, CX, CY - 30);
  }
  spr.drawString(pairMsg, CX, CY + 80);
  spr.setFont(&fonts::lgfxJapanGothic_16);
  spr.setTextColor((uint32_t)COL_SUB);
  if (!pairDoneMs) {
    const uint32_t left = (PAIR_TIMEOUT_MS - (millis() - pairStartMs)) / 1000;
    snprintf(line, sizeof(line), "あと %lu 秒   A か B でやめる", (unsigned long)left);
    spr.drawString(line, CX, CY + 120);
  }
  snprintf(line, sizeof(line), "自分 ID %s", myId);
  spr.drawString(line, CX, CY + 145);
  spr.pushSprite(0, 0);
}

// ---- 顔（スタックチャン）----
// faceSpr に描く。talking = 話している（口が動く）
void renderFace(float open, bool talking, bool blink) {
  faceSpr.fillScreen(TFT_BLACK);
  const int c = FACE_SPR / 2;
  stackchan::FaceState fs;
  fs.eyesOpen = !blink;
  fs.mouthOpen = talking ? open : 0;
  stackchan::drawFace(faceSpr, c, c, fs);
}

void renderCurrentFace() {
  renderFace(mouthOpen, state == State::Listening, millis() < blinkUntil);
}

int faceX() { return CX - FACE_SPR / 2; }
int faceY() { return CY + FACE_DY - FACE_SPR / 2; }

// 顔だけを画面に出す（聞いている間の口パク用。全部描き直すより速い）
void pushFaceOnly() {
  renderCurrentFace();
  faceSpr.pushSprite(faceX(), faceY());
}

void draw() {
  spr.fillScreen(TFT_BLACK);
  spr.setTextDatum(middle_center);
  if (state == State::Pairing) {
    drawPairing();
    return;
  }
  char line[64];
  const uint32_t now = millis();

  // 上: 自分と相手の ID
  spr.setFont(&fonts::lgfxJapanGothic_16);
  spr.setTextColor((uint32_t)COL_SUB);
  if (paired) snprintf(line, sizeof(line), "自分 %s   相手 %s", myId, partnerId);
  else snprintf(line, sizeof(line), "ID %s  （ペアなし）", myId);
  spr.drawString(line, CX, 50);

  // 受信レベル（緑 = 強い、黄 = ふつう、赤 = 弱い、灰 = 届かない）
  const bool heard = lastHeardMs != 0 && now - lastHeardMs <= LOST_MS;
  const uint32_t lvCol = !heard ? 0x808080 : rssiNow >= -70 ? 0x34C759 : rssiNow >= -85 ? 0xFFCC00 : 0xFF3B30;
  spr.setFont(&fonts::lgfxJapanGothic_20);
  spr.setTextColor(lvCol);
  if (!paired) line[0] = 0;
  else if (!heard) snprintf(line, sizeof(line), "相手に届かない");
  else if (pingRate >= 0 && state == State::Idle) snprintf(line, sizeof(line), "受信 %d dBm   届く %d%%", rssiNow, pingRate);
  else snprintf(line, sizeof(line), "受信 %d dBm", rssiNow);
  spr.drawString(line, CX, 80);

  // まんなか: スタックチャン（話している時は赤い輪）
  renderCurrentFace();
  faceSpr.pushSprite(&spr, faceX(), faceY());
  if (state == State::Talking) {
    for (int r = 0; r < 6; r++) spr.drawCircle(CX, CY + FACE_DY, FACE_SPR / 2 + 2 + r, (uint32_t)COL_TX);
  }

  // 下: 今の様子
  const char* label = paired ? "B を押して話す" : "A 長押しでペアリング";
  uint32_t col = TFT_WHITE;
  if (state == State::Talking) { label = "● 話しています"; col = COL_TX; }
  if (state == State::Listening) { label = "◀ 相手が話しています"; col = COL_RX; }
  spr.setFont(&fonts::lgfxJapanGothic_24);
  spr.setTextColor(col);
  spr.drawString(label, CX, CY + 160);

  char help[64];
  spr.setFont(&fonts::lgfxJapanGothic_16);
  spr.setTextColor((uint32_t)COL_SUB);
  snprintf(help, sizeof(help), "A: 音量 %s   長押し: ペア", VOLUME_NAMES[volIdx]);
  spr.drawString(help, CX, CY + 190);
  spr.pushSprite(0, 0);
}

// ---------------- 話す ----------------
void applyMicMag() {
  auto mc = M5.Mic.config();
  mc.magnification = MIC_MAGS[micMagIdx];
  M5.Mic.config(mc);
}

void startTalking() {
  state = State::Talking;
  txPeak = 0;
  txSumSq = 0;
  txSumN = 0;
  draw();
  M5.Speaker.end();
  applyMicMag();  // 倍率は begin の前に決める
  if (!M5.Mic.begin()) Serial.println("[PTT] Mic.begin FAILED");
  micQueued = 0;
  txState = adpcm::State{};
  Serial.println("[PTT] talk start");
}

void talkLoop() {
  if (M5.BtnB.isPressed()) {
    // 次の 25ms の録音を頼む（2つ先まで頼める。いっぱいなら、1つ録り終わるまでここで待つ）
    if (M5.Mic.record(micRing[micQueued % MIC_RING], FRAME, RATE)) {
      micQueued++;
      // 2つ前に頼んだ分は録り終わっている
      if (micQueued >= 3) {
        const uint32_t done = micQueued - 3;
        const int16_t* pcm = micRing[done % MIC_RING];
        // 音の大きさ（話し始めの 4 つ = 100ms は、マイクを入れた時の「プツッ」が入るので数えない）
        if (done >= 4) {
          for (size_t i = 0; i < FRAME; i++) {
            const int v = abs((int)pcm[i]);
            if (v > txPeak) txPeak = v;
            txSumSq += (double)pcm[i] * pcm[i];
          }
          txSumN += FRAME;
        }
        sendFrame(pcm, done == 0 ? FLAG_START : 0);
      }
    }
    return;
  }
  // 離した: 残りの録音が終わるのを待って、残りを送る
  while (M5.Mic.isRecording()) delay(1);
  for (uint32_t i = micQueued >= 2 ? micQueued - 2 : 0; i < micQueued; i++) {
    sendFrame(micRing[i % MIC_RING], i == 0 ? FLAG_START : 0);
  }
  for (int i = 0; i < END_REPEAT; i++) {
    sendFrame(nullptr, FLAG_END);
    delay(5);
  }
  M5.Mic.end();
  // スピーカーは入れない（待っている間にアンプが入っていると、電波の揺れを拾ってピーと鳴るため）
  txRms = txSumN ? (int)sqrt(txSumSq / txSumN) : 0;
  Serial.printf("[PTT] talk end  frames=%lu  mag=x%u  peak=%d  rms=%d\n", (unsigned long)micQueued, MIC_MAGS[micMagIdx], txPeak, txRms);
  state = State::Idle;
  draw();
}

// ---------------- 聞く ----------------
void startListening() {
  state = State::Listening;
  playing = false;
  rxEnding = false;
  fifoHead = fifoCount = 0;
  // 声が届いた時だけアンプを入れる（最初の 75ms をためている間に間に合う）
  M5.Speaker.begin();
  M5.Speaker.setVolume(VOLUMES[volIdx]);
  // 聞き始めの合図のバイブ
  M5.Power.setVibration(150);
  vibOffMs = millis() + 80;
  draw();
  Serial.println("[PTT] listen start");
}

// 受け取った声を 2 倍に大きくする（マイクは x4 のまま、きれいな音で送る）
//   大きい音は、割れないように頭を丸める（20000 を超えた分は 1/4 だけ足す。最大でも 31383 で止まる）
void boost(int16_t* pcm, size_t n) {
  constexpr int KNEE = 20000;
  for (size_t i = 0; i < n; i++) {
    int v = pcm[i] * 2;
    const int a = v < 0 ? -v : v;
    if (a > KNEE) {
      const int s = KNEE + (a - KNEE) / 4;
      v = v < 0 ? -s : s;
    }
    pcm[i] = (int16_t)v;
  }
}

void handlePacket(const Packet& p, uint32_t now) {
  if (state == State::Talking) return;  // 自分が話している間は聞かない
  const bool start = p.flags & FLAG_START;
  if (state == State::Idle) {
    if (p.flags & FLAG_END) return;  // 終わりの合図の残り
    startListening();
    rxNextSeq = p.seq;
  }
  lastRxMs = now;
  rxCount++;
  if (!start && p.seq != rxNextSeq) rxLost += (uint16_t)(p.seq - rxNextSeq);
  rxNextSeq = p.seq + 1;

  if (p.flags & FLAG_END) {
    rxEnding = true;
    return;
  }
  // 戻して、再生待ちの列に入れる（列があふれそうなら、古いものを捨てる）
  adpcm::State st;
  st.predicted = p.predicted;
  st.index = p.index;
  adpcm::decode(p.data, FRAME, pcmRing[pcmWrite], st);
  boost(pcmRing[pcmWrite], FRAME);
  {
    double sum = 0;
    const int16_t* q = pcmRing[pcmWrite];
    for (size_t i = 0; i < FRAME; i++) sum += (double)q[i] * q[i];
    pcmLevel[pcmWrite] = (int)sqrt(sum / FRAME);
  }
  if (fifoCount >= PCM_RING - 4) {
    fifoHead = (fifoHead + 1) % PCM_RING;
    fifoCount--;
  }
  playFifo[(fifoHead + fifoCount) % PCM_RING] = pcmWrite;
  fifoCount++;
  pcmWrite = (pcmWrite + 1) % PCM_RING;
}

void listenLoop(uint32_t now) {
  if (!playing && (fifoCount >= PREBUFFER || (rxEnding && fifoCount > 0))) playing = true;
  // スピーカーは 2 つ先まで頼める
  while (playing && fifoCount > 0 && M5.Speaker.isPlaying(0) < 2) {
    M5.Speaker.playRaw(pcmRing[playFifo[fifoHead]], FRAME, RATE, false, 1, 0, false);
    // 口の開き: 声の大きさ（平均）で決める。小さい音（息や雑音）では開かない
    const float lv = (pcmLevel[playFifo[fifoHead]] - MOUTH_QUIET) / (float)MOUTH_FULL;
    mouthTarget = lv < 0 ? 0 : (lv > 1 ? 1 : lv);
    fifoHead = (fifoHead + 1) % PCM_RING;
    fifoCount--;
  }
  // 口パク: 0.05 秒ごとに顔だけ描き直す
  if (now - lastFaceMs >= 50) {
    lastFaceMs = now;
    if (fifoCount == 0 && M5.Speaker.isPlaying(0) == 0) mouthTarget = 0;
    mouthOpen += (mouthTarget - mouthOpen) * 0.6f;
    pushFaceOnly();
  }
  const bool quiet = rxEnding || now - lastRxMs > RX_TIMEOUT_MS;
  if (quiet && fifoCount == 0 && M5.Speaker.isPlaying(0) == 0) {
    Serial.printf("[PTT] listen end  recv=%lu  lost=%lu\n", (unsigned long)rxCount, (unsigned long)rxLost);
    M5.Speaker.end();  // 聞き終わったらアンプを切る
    mouthOpen = mouthTarget = 0;
    state = State::Idle;
    draw();
  }
}

// ---------------- ペアリング ----------------
// 2台とも A を長押しすると、0.1 秒ごとに「ここにいます（乱数つき）」を全員に向けて送る。
// 相手の名乗りが届いたら「見つけた（相手の MAC）」をつけて送る。
// お互いに「見つけた」が届いたら決まり。鍵 = 2台の乱数を混ぜたもの（2台とも同じ鍵になる）
void startPairing() {
  pairHoldUsed = true;
  state = State::Pairing;
  esp_fill_random(pairNonce, sizeof(pairNonce));
  pairHasCand = false;
  pairDoneMs = 0;
  pairStartMs = millis();
  pairLastSendMs = 0;
  pairMsg = "相手の時計も A を長押し";
  M5.Power.setVibration(150);
  vibOffMs = millis() + 60;
  Serial.println("[PAIR] start");
  draw();
}

void sendPairPkt() {
  PairPkt k{};
  k.magic = PAIR_MAGIC;
  memcpy(k.nonce, pairNonce, 16);
  k.got = pairHasCand ? 1 : 0;
  if (pairHasCand) memcpy(k.gotMac, pairCandMac, 6);
  esp_now_send(BROADCAST, reinterpret_cast<const uint8_t*>(&k), sizeof(k));
}

void handlePair(const RxItem& it, uint32_t now) {
  PairPkt k;
  memcpy(&k, &it.p, sizeof(k));
  if (memcmp(it.mac, myMac, 6) == 0) return;
  if (!pairHasCand) {
    // 最初に見つけた時計を相手の候補にする
    pairHasCand = true;
    memcpy(pairCandMac, it.mac, 6);
    memcpy(pairCandNonce, k.nonce, 16);
    pairMsg = "見つけた！";
    Serial.printf("[PAIR] found %02X%02X\n", it.mac[4], it.mac[5]);
    draw();
  }
  if (memcmp(it.mac, pairCandMac, 6) != 0) return;  // 候補でない時計は無視
  memcpy(pairCandNonce, k.nonce, 16);
  if (pairDoneMs == 0 && k.got && memcmp(k.gotMac, myMac, 6) == 0) {
    // 相手も自分を見つけている → 決まり
    memcpy(partnerMac, pairCandMac, 6);
    for (int i = 0; i < 16; i++) partnerKey[i] = pairNonce[i] ^ pairCandNonce[i];
    paired = true;
    savePair();
    addPartnerPeer();
    pingSeen = false;
    rssiMin = 0;
    lastHeardMs = 0;
    pairDoneMs = now;
    pairMsg = "ペアになりました";
    M5.Power.setVibration(200);
    vibOffMs = now + 300;
    draw();
  }
}

void pairLoop(uint32_t now) {
  if (now - pairLastSendMs >= PAIR_SEND_MS) {
    pairLastSendMs = now;
    sendPairPkt();
  }
  // 決まった後、少し名乗り続けてから戻る
  if (pairDoneMs && now - pairDoneMs >= PAIR_LINGER_MS) {
    state = State::Idle;
    draw();
    return;
  }
  // やめる: 時間切れ、または B か A を押した
  if (!pairDoneMs && (now - pairStartMs >= PAIR_TIMEOUT_MS || M5.BtnB.wasPressed() || M5.BtnA.wasClicked())) {
    Serial.println("[PAIR] cancel");
    state = State::Idle;
    draw();
    return;
  }
  static uint32_t lastDraw = 0;
  if (now - lastDraw >= 500) {
    lastDraw = now;
    draw();
  }
}

}  // namespace

void begin() {
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setBrightness(128);
  CX = M5.Display.width() / 2 + 1;
  CY = M5.Display.height() / 2;
  spr.setPsram(true);
  spr.setColorDepth(16);
  spr.createSprite(M5.Display.width(), M5.Display.height());
  faceSpr.setPsram(true);
  faceSpr.setColorDepth(16);
  faceSpr.createSprite(FACE_SPR, FACE_SPR);

  for (int i = 0; i < MIC_RING; i++) micRing[i] = (int16_t*)heap_caps_malloc(FRAME * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  for (int i = 0; i < PCM_RING; i++) pcmRing[i] = (int16_t*)heap_caps_malloc(FRAME * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  rxQueue = xQueueCreate(32, sizeof(RxItem));

  M5.Speaker.setVolume(VOLUMES[volIdx]);
  M5.Speaker.end();  // 待っている間はアンプを切っておく（ピー音よけ）
  loadPair();
  setupRadio();
  draw();
}

void loop() {
  M5.update();
  const uint32_t now = millis();

  // まばたき（3〜6 秒に 1 回、0.15 秒）
  if (now >= nextBlinkMs) {
    blinkUntil = now + 150;
    nextBlinkMs = now + 3000 + esp_random() % 3000;
  }
  if (vibOffMs && now >= vibOffMs) {
    M5.Power.setVibration(0);
    vibOffMs = 0;
  }

  RxItem it;
  while (xQueueReceive(rxQueue, &it, 0) == pdTRUE) {
    if (it.len == sizeof(PairPkt)) {
      handlePair(it, now);
      continue;
    }
    noteRssi(it.rssi, now);
    if (it.len == sizeof(Ping)) {
      heardThisSec++;
      // 番号が飛んでいたら、いくつ・何秒抜けたかを記録する
      const uint16_t seq = it.p.seq;
      if (pingSeen && seq != pingNextSeq) {
        const uint16_t missed = (uint16_t)(seq - pingNextSeq);
        pingMissedTotal += missed;
        if (missed >= 2) {
          Serial.printf("[GAP] t=%lu.%01lus  missed=%u  silent=%lums  rssi_before=%d  rssi_after=%d\n",
                        (unsigned long)(now / 1000), (unsigned long)(now % 1000 / 100), missed,
                        (unsigned long)(now - pingLastMs), pingLastRssi, (int)it.rssi);
        }
      }
      pingSeen = true;
      pingNextSeq = seq + 1;
      pingLastMs = now;
      pingLastRssi = it.rssi;
    } else {
      handlePacket(it.p, now);
    }
  }

  // 1秒に 5 回 Ping を送る。待っている間だけでなく、相手の声を聞いている間も送る
  // （話している側は、話している間も相手の Ping を受け取れるので、話し終わった時に「届かない」と出ない）
  if ((state == State::Idle || state == State::Listening) && now - lastPingTxMs >= PING_MS) {
    // 画面を描く間に遅れても、1秒 5 回を守る（遅れた分は次を早める）
    lastPingTxMs = (now - lastPingTxMs > PING_MS * 3) ? now : lastPingTxMs + PING_MS;
    sendPing();
  }
  // 待っている間は、届いた割合と受信レベルを画面に出す
  if (state == State::Idle) {
    if (now - rateWindowMs >= 1000) {
      // 相手も待っている時だけ数える（相手が話していると Ping は来ない）
      pingRate = (int)(heardThisSec * 100 / (1000 / PING_MS));
      if (pingRate > 100) pingRate = 100;
      // チャンネルが 1 から勝手に動いていないかも見る（動いていたら、相手と話せなくなる）
      uint8_t ch = 0;
      wifi_second_chan_t ch2;
      esp_wifi_get_channel(&ch, &ch2);
      Serial.printf("[PTT] t=%lus  rssi=%d  min=%d  ping=%d%%  missTotal=%lu  ch=%u\n", (unsigned long)(now / 1000), rssiNow,
                    rssiMin, pingRate, (unsigned long)pingMissedTotal, ch);
      heardThisSec = 0;
      rateWindowMs = now;
    }
    if (now - lastIdleDrawMs >= 250) {
      lastIdleDrawMs = now;
      draw();
    }
  } else {
    heardThisSec = 0;
    rateWindowMs = now;
  }

  switch (state) {
    case State::Idle:
      if (!M5.BtnA.isPressed()) pairHoldUsed = false;
      if (M5.BtnA.pressedFor(PAIR_HOLD_MS) && !pairHoldUsed) {
        startPairing();
      } else if (M5.BtnB.wasPressed() && paired) {
        startTalking();
      } else if (M5.BtnA.wasClicked()) {
        volIdx = (volIdx + 1) % 3;
        M5.Speaker.setVolume(VOLUMES[volIdx]);
        draw();
      }
      break;
    case State::Talking:
      talkLoop();
      break;
    case State::Listening:
      listenLoop(now);
      break;
    case State::Pairing:
      pairLoop(now);
      break;
  }
  delay(1);
}

}  // namespace ptt
