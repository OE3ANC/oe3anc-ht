// SPDX-License-Identifier: GPL-3.0-or-later
#include <ht/fusion_codec.hpp>
#include "vendor/baocoder/include/ambe.h"
#include <string.h>

namespace ht {
namespace fusion {
Codec::~Codec() {
    ambe_encoder_destroy(encoder_);
    ambe_decoder_destroy(decoder_);
}

bool Codec::init() {
    if (!encoder_) {
        encoder_ = ambe_encoder_create();
    }
    if (!decoder_) {
        decoder_ = ambe_decoder_create();
        if (decoder_) {
            // Bound unvoiced synthesis work on C62. The upstream default (3)
            // exceeded the 20 ms block budget in the first FT-5D bench test.
            ambe_decoder_set_uvquality(decoder_, 1);
        }
    }
    return encoder_ && decoder_;
}

void Codec::reset() {
    if (encoder_) {
        ambe_encoder_reset(encoder_);
    }
    if (decoder_) {
        ambe_decoder_reset(decoder_);
    }
}

bool Codec::encode(const int16_t pcm[pcm_samples], uint8_t bits[voice_bits]) {
    if (!encoder_ || !pcm || !bits) {
        return false;
    }
    ambe_frame_info info = {};
    return ambe_encode_bits(encoder_, pcm, bits, &info) == 0;
}

bool Codec::decode(const uint8_t bits[voice_bits], int16_t pcm[pcm_samples]) {
    if (!decoder_ || !pcm || !bits) {
        return false;
    }
    for (unsigned i = 0; i < voice_bits; ++i) {
        if (bits[i] > 1) {
            return false;
        }
    }
    ambe_frame_info info = {};
    const int result = ambe_decode_bits(decoder_, bits, pcm, &info);
    // Upstream deliberately cannot synthesize AMBE signalling tone frames.
    if (result < 0 || info.type == AMBE_FRAME_TONE || info.type == AMBE_FRAME_ERASURE) {
        memset(pcm, 0, pcm_samples * sizeof(int16_t));
        return false;
    }
    return true;
}
} // namespace fusion
} // namespace ht
