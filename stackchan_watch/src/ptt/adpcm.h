// IMA ADPCM（16ビットの音を 4ビットに縮める、かんたんな圧縮）
//   ・1つの音を 4ビットにするので、大きさは 1/4 になる（16kHz なら 1秒 8KB）
//   ・合図ごとに「その時の状態（予測値と段階）」を一緒に送るので、途中の合図が抜けても、次の合図から元に戻せる
#pragma once

#include <stdint.h>
#include <stddef.h>

namespace adpcm {

struct State {
  int16_t predicted = 0;
  uint8_t index = 0;
};

// pcm（n 個、n は偶数）を out（n/2 バイト）に縮める。state は進む
void encode(const int16_t* pcm, size_t n, uint8_t* out, State& state);

// in（n/2 バイト）を pcm（n 個）に戻す。state は進む
void decode(const uint8_t* in, size_t n, int16_t* pcm, State& state);

}  // namespace adpcm
