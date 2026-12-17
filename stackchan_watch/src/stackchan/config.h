// スタックチャン時計の定数
#pragma once

#include <stdint.h>

namespace stackchan {

// ---- 顔（M5Stack-Avatar の標準の顔の座標。320×240 の中の位置）----
// 顔の回転の中心を、画面の中心からずらす量（画面のドット。約10.5ドットで1mm）
// 下に電池があるので、顔が少し下に見える → 上へ（約2mm＝-21 は上げすぎだったので、約1mm）
constexpr int   FACE_OFFSET_Y = -10;
constexpr float FACE_SCALE = 2.0f;   // 466px の丸い画面に合わせて2倍（目と口の「位置」の広がり）
constexpr float PART_SCALE = 0.7f;   // 目・口の「大きさ」だけを小さくする（1.0 でライブラリと同じ）
// 画面は約10.5ドットで1mm。顔の座標は2倍で描くので、顔の座標の1 ≒ 0.19mm
constexpr float EYE_SPACING = 0.6f;  // 目と目の間隔（1.0 でライブラリと同じ。小さいほど目が寄る。0.75→0.6 で片目 約2mm 内側）
constexpr float FACE_CENTER_X = 160; // 目を寄せる時の中心（320×240 のまん中）
constexpr float EYE_DOWN = 21;       // 目を下（口の方）へずらす量（顔の座標。15→31 で 約3mm 下。プレストークでは目と口が近く見えたので 31→21 で 約2mm 上へ）
constexpr float EYE_R      = 8;
// ライブラリの元の値は、右の目が 3 下（y=96）、口が 3 右にずれていて左右非対称。
// 画面の左の目を基準に、160 を中心にした左右対称にそろえた
// （元のスタックチャンには眉がないので、眉は描かない）
constexpr float EYE_R_X = 90,  EYE_R_Y = 93;    // 画面の左の目
constexpr float EYE_L_X = 230, EYE_L_Y = 93;    // 画面の右の目（元は y=96）
constexpr float MOUTH_X = 160, MOUTH_Y = 148;   // （元は x=163）
constexpr float MOUTH_MIN_W = 50, MOUTH_MAX_W = 90;
constexpr float MOUTH_MIN_H = 4,  MOUTH_MAX_H = 36;  // 開いた時の高さ（ライブラリは 60。開きすぎに見えたので 36）

constexpr uint32_t COL_FACE = 0xFFFFFF;  // 顔のパーツの色（背景は黒）

// ---- 怒りマーク（怒りの時、おでこの右上に赤で）----
// 目は (118, 124) と (202, 124)。顔の座標の1 ≒ 0.19mm
constexpr float    ANGER_X = 198, ANGER_Y = 96;   // マークの中心
constexpr float    ANGER_GAP = 2.2f;              // 中心からカギの角まで
constexpr float    ANGER_LEN = 5.0f;              // カギの長さ
constexpr float    ANGER_W   = 2.4f;              // 線の太さ
constexpr uint32_t COL_ANGER = 0xFF3B3B;

// ---- ハート（笑顔の時、おでこの右上にピンクで）----
// 最初は怒りマークと同じ (198, 96)。そこから 約3mm 上・約4mm 外側へ（顔の座標の1 ≒ 0.19mm）
constexpr float    HEART_X = 219, HEART_Y = 80;  // ハートの中心
constexpr float    HEART_R = 3.4f;               // 上の2つの丸の半径（ハートの幅は約4倍）
constexpr uint32_t COL_HEART = 0xFF6FB5;

// ---- 涙（悲しいの時、画面の左の目の下に水色で1つ）----
constexpr float    TEAR_R   = 3.6f;    // 雫の丸の半径
constexpr float    TEAR_GAP = 2.0f;    // 目の下から雫の先まで
constexpr uint32_t COL_TEAR = 0x6EC6FF;

// ---- 寝ている時（ミュート）の Zzz（頭の右上に、小さい Z から順に出る）----
constexpr float    ZZZ_X[3] = {186, 198, 212};
constexpr float    ZZZ_Y[3] = {84, 68, 50};
constexpr float    ZZZ_S[3] = {7, 9, 11};      // Z の大きさ
constexpr float    ZZZ_W = 2.0f;               // 線の太さ
constexpr float    ZZZ_RISE = 6.0f;            // 1周の間にのぼる量
constexpr uint32_t ZZZ_CYCLE_MS = 2400;
constexpr uint32_t ZZZ_FRAME_MS = 100;         // Zzz を描き直す間隔
constexpr uint32_t COL_ZZZ = 0xCFE8FF;

// ---- 回転 ----
// 12時間で1周（1分で0.5度）。確認用に、B長押しで早送り（DEMO_SPEED 倍）にできる
constexpr float DEMO_SPEED = 720.0f;    // 12時間を1分で回す

// ---- まばたき ----
constexpr uint32_t BLINK_MS = 140;
constexpr uint32_t BLINK_INTERVAL_MIN = 2200;
constexpr uint32_t BLINK_INTERVAL_MAX = 4700;

// ---- 消灯 ----
// 黒が多い顔なので画面の電力は小さい。ただ有機EL（AMOLED）は同じ絵を出し続けると焼き付くことがある
// （顔は回るが、下の電池マークは動かない）ので、長めの5分で消す（1分 → 20秒 → 5分）
constexpr bool     SCREEN_OFF_ENABLED = true;          // false にすると消灯しない（焼き付きと電池の減りに注意）
constexpr uint32_t SCREEN_OFF_MS = 5UL * 60 * 1000;    // さわらないと消すまでの時間

// ---- 声 ----
constexpr uint8_t  SPEAKER_VOLUME   = 180;   // 声のファイルは一番大きい所 0.5。これ以上にすると割れやすい
constexpr float    MOUTH_GAIN       = 1.6f;  // 音の大きさ → 口の開き具合
constexpr uint32_t NO_VOICE_TALK_MS = 2600;  // 声のファイルがない時の口パクの長さ

// ---- ミュート ----
constexpr uint32_t MUTE_HOLD_MS = 2000;
constexpr uint32_t MUTE_VIB_MS  = 150;

// ---- 電池（画面の下）----
constexpr int      BAT_Y       = 440;
constexpr int      BAT_ICON_W  = 32;
constexpr int      BAT_ICON_H  = 16;
constexpr uint32_t BAT_READ_MS = 60000;
constexpr uint32_t BAT_GREEN   = 0x34C759;
constexpr uint32_t BAT_YELLOW  = 0xFFCC00;
constexpr uint32_t BAT_RED     = 0xFF3B30;

// ======== Watch（スタックチャン時計の、時計らしいモード）========
// 表情・喋る・ミュートは同じ。顔は回さない（まっすぐのまま）。加えて:
//   ・周りに 60 個の目盛（5分ごとは長め）
//   ・点いている時にタッチすると、順番に出す:
//       ① 短針: 指している所の目盛がピンク
//       ② 長針: 12時の位置から LED の線がぐるっと回って、今の「分」で止まる
//       ③ 口が縦長に開いて、日付（年・月・日・曜日）
//     タッチから10秒たつか、もう一度タッチすると全部消える
//   ・画面を点けるためのタッチでは、何も出さない
constexpr uint32_t WATCH_SCREEN_OFF_MS = 60UL * 1000;  // Watch は1分で消す（目盛が動かないので焼き付き対策）
constexpr int      WATCH_BAT_Y = 398;                   // 電池（下の目盛とぶつからないように上げる）

// 目盛（画面の中心からの半径。画面の半径は約233）
constexpr int      TICK_R_OUT    = 228;
constexpr int      TICK_LEN      = 10;   // 1分ごと
constexpr int      TICK_LEN_BIG  = 22;   // 5分ごと
constexpr float    TICK_W        = 1.2f; // 太さの半分
constexpr float    TICK_W_BIG    = 2.6f;
constexpr uint32_t COL_TICK      = 0x505058;
constexpr uint32_t COL_TICK_BIG  = 0x9A9AA4;

// LED の線（目盛の内側の輪）
constexpr int      LED_R         = 200;  // 線の真ん中の半径
constexpr int      LED_W         = 6;    // 線の太さ
constexpr int      LED_GLOW      = 6;    // 外側のにじみの幅
constexpr int      LED_HEAD_R    = 9;    // 先の光の玉
constexpr uint32_t COL_LED       = 0x40D8FF;
constexpr uint32_t HOUR_LEAD_MS  = 400;  // タッチして短針（ピンク）が出てから、長針が回り始めるまで
constexpr uint32_t SWEEP_MS      = 800;  // 12時から今の分まで回る時間（最後はゆっくり止まる）。回り終わると口が開いて日付

// 短針（ピンク）: 短針が指している所の目盛をピンクにする
constexpr uint32_t COL_HOUR       = 0xFF4FD8;  // ピンク
constexpr int      HOUR_MARK_LEN  = 26;        // ピンクの目盛の長さ（5分ごとの目盛より少し長い）
constexpr float    HOUR_MARK_W    = 3.4f;

// 日付の口（画面のドット）。顔の座標では FACE_SCALE で割る
constexpr int      DATE_W_PX     = 92;
constexpr int      DATE_H_PX     = 140;
constexpr int      DATE_PAD_PX   = 8;
constexpr float    DATE_CY       = 158;   // 口の中心（顔の座標。ふつうの口は 148）
constexpr uint32_t DATE_OPEN_MS  = 220;   // 口が開く・閉じる時間
constexpr uint32_t DATE_SHOW_MS  = 10000; // タッチしてから、短針・長針・日付を全部消すまで

}  // namespace stackchan
