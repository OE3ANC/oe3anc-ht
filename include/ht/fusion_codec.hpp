// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <ht/ambe_codec.h>
#include <ht/fusion.hpp>

namespace ht {
namespace fusion {
// One processing owner. Host state allocation occurs only during init, outside
// audio callbacks. Provider descriptors must remain immutable and outlive the Codec instance.
class Codec {
  public:
    Codec() = default;
    ~Codec();
    Codec(const Codec &) = delete;
    Codec &operator=(const Codec &) = delete;
    bool init();
    bool init(const ht_ambe_codec_api *provider);
    void reset();
    bool encode(const int16_t pcm[pcm_samples], uint8_t bits[voice_bits]);
    bool decode(const uint8_t bits[voice_bits], int16_t pcm[pcm_samples]);
    bool available() const { return state_ != nullptr; }
    uint32_t capabilities() const { return available() ? api_->capabilities : 0; }
    int error() const { return error_; }

  private:
    const ht_ambe_codec_api *api_ = nullptr;
    void *allocation_ = nullptr;
    void *state_ = nullptr;
    int error_ = 0;
};
} // namespace fusion
} // namespace ht
