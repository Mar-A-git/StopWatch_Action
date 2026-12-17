// WiFi + NTP で RTC の時刻を合わせる
//
// ・電源を入れた時は必ず、main.cpp が netTimeSyncAtBoot を呼ぶ（どのモードでも）
//   ・合わせ終わるまで待つ。失敗したら、もう一度（全部で2回）。それでもダメなら、RTC に残っている時刻を使う
//   ・合わせ終わったら WiFi は切る（このあと ESP-NOW を使うモードでも、ぶつからない）
// ・メニューでモードを切り替えた時（A＋B の再起動）は合わせない（時刻が消えていたら、電源を入れ直す）
// ・その後、定期的に合わせ直すことはしない（ずれたら電源を入れ直す）
#pragma once

#include <stdint.h>

// RTC の時刻が残っているか（2025年より前なら、消えている）
bool netTimeRtcValid();

// その場で（終わるまで待って）時刻を合わせる
//   connectTimeoutMs: WiFi につながるまで待つ時間（外では見つからないので短めに）
//   attempts: 試す回数
enum class NetSyncResult { Ok, Failed, NoSetting };
NetSyncResult netTimeSyncAtBoot(uint32_t connectTimeoutMs, int attempts);

// ログ用
const char* netTimeStateName();
const char* netTimeLastSyncText();
