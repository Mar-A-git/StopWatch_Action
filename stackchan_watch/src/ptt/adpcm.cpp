#include "adpcm.h"

namespace adpcm {
namespace {

const int8_t INDEX_TABLE[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};

const int16_t STEP_TABLE[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

inline int clampIndex(int i) { return i < 0 ? 0 : i > 88 ? 88 : i; }
inline int clamp16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

// 1つの 4ビットの値から、次の予測値を求める（encode と decode で同じ計算）
inline void step(uint8_t code, int& pred, int& index) {
  const int s = STEP_TABLE[index];
  int diff = s >> 3;
  if (code & 4) diff += s;
  if (code & 2) diff += s >> 1;
  if (code & 1) diff += s >> 2;
  pred = clamp16((code & 8) ? pred - diff : pred + diff);
  index = clampIndex(index + INDEX_TABLE[code]);
}

uint8_t encodeOne(int sample, int& pred, int& index) {
  const int s = STEP_TABLE[index];
  int diff = sample - pred;
  uint8_t code = 0;
  if (diff < 0) {
    code = 8;
    diff = -diff;
  }
  if (diff >= s) { code |= 4; diff -= s; }
  if (diff >= (s >> 1)) { code |= 2; diff -= s >> 1; }
  if (diff >= (s >> 2)) { code |= 1; }
  step(code, pred, index);
  return code;
}

}  // namespace

void encode(const int16_t* pcm, size_t n, uint8_t* out, State& state) {
  int pred = state.predicted, index = state.index;
  for (size_t i = 0; i + 1 < n; i += 2) {
    const uint8_t lo = encodeOne(pcm[i], pred, index);
    const uint8_t hi = encodeOne(pcm[i + 1], pred, index);
    out[i / 2] = lo | (hi << 4);
  }
  state.predicted = (int16_t)pred;
  state.index = (uint8_t)index;
}

void decode(const uint8_t* in, size_t n, int16_t* pcm, State& state) {
  int pred = state.predicted, index = state.index;
  for (size_t i = 0; i + 1 < n; i += 2) {
    const uint8_t b = in[i / 2];
    step(b & 0x0F, pred, index);
    pcm[i] = (int16_t)pred;
    step(b >> 4, pred, index);
    pcm[i + 1] = (int16_t)pred;
  }
  state.predicted = (int16_t)pred;
  state.index = (uint8_t)index;
}

}  // namespace adpcm
