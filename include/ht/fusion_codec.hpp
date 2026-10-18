// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <ht/fusion.hpp>
struct ambe_encoder;
struct ambe_decoder;

namespace ht {
namespace fusion {
// One processing owner. init allocates codec states once outside audio callbacks;
// encode/decode/reset do not allocate. Never copy. PCM is mono8kHz,160 samples.
class Codec {
  public:
    Codec() = default;
    ~Codec();
    Codec(const Codec &) = delete;
    Codec &operator=(const Codec &) = delete;
    bool init();
    void reset();
    bool encode(const int16_t pcm[pcm_samples], uint8_t bits[voice_bits]);
    bool decode(const uint8_t bits[voice_bits], int16_t pcm[pcm_samples]);

  private:
    ambe_encoder *encoder_ = nullptr;
    ambe_decoder *decoder_ = nullptr;
};
} // namespace fusion
} // namespace ht
