// SPDX-License-Identifier: GPL-3.0-or-later
#include <ht/fusion_codec.hpp>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

namespace ht {
namespace fusion {
Codec::~Codec() {
    free(allocation_);
}

bool Codec::init() {
    return init(ht_ambe_codec_provider());
}

bool Codec::init(const ht_ambe_codec_api *provider) {
    if (provider == api_ && state_) {
        return true;
    }
    free(allocation_);
    allocation_ = nullptr;
    state_ = nullptr;
    api_ = nullptr;
    error_ = -ENODEV;
    if (!provider) {
        return false;
    }
    error_ = -EPROTONOSUPPORT;
    if (provider->abi_version != HT_AMBE_CODEC_ABI_VERSION ||
        provider->struct_size != sizeof(ht_ambe_codec_api)) {
        return false;
    }
    error_ = -EINVAL;
    const uint32_t caps = provider->capabilities;
    const uint32_t alignment = provider->state_alignment;
    // Bound untrusted metadata before allocation. Overallocate for alignment,
    // independent of malloc's target-specific natural alignment.
    if (!caps || (caps & ~(HT_AMBE_CAP_ENCODE | HT_AMBE_CAP_DECODE)) ||
        provider->sample_rate != HT_AMBE_CODEC_SAMPLE_RATE ||
        provider->pcm_samples != pcm_samples || provider->voice_bits != voice_bits ||
        !provider->state_size || provider->state_size > 65536 ||
        !alignment || alignment > 256 || (alignment & (alignment - 1)) ||
        !provider->init || !provider->reset ||
        ((caps & HT_AMBE_CAP_ENCODE) && !provider->encode) ||
        ((caps & HT_AMBE_CAP_DECODE) && !provider->decode)) {
        return false;
    }
    allocation_ = calloc(1, provider->state_size + alignment - 1);
    error_ = -ENOMEM;
    if (!allocation_) {
        return false;
    }
    const uintptr_t address = reinterpret_cast<uintptr_t>(allocation_);
    void *state = reinterpret_cast<void *>((address + alignment - 1) &
                                          ~static_cast<uintptr_t>(alignment - 1));
    error_ = -EIO;
    if (provider->init(state) != HT_AMBE_CODEC_OK) {
        free(allocation_);
        allocation_ = nullptr;
        return false;
    }
    api_ = provider;
    state_ = state;
    error_ = 0;
    return true;
}

void Codec::reset() {
    if (state_) {
        api_->reset(state_);
    }
}

bool Codec::encode(const int16_t pcm[pcm_samples], uint8_t bits[voice_bits]) {
    if (!bits) {
        return false;
    }
    if (!pcm || !(capabilities() & HT_AMBE_CAP_ENCODE) ||
        api_->encode(state_, pcm, bits) != HT_AMBE_CODEC_OK) {
        memset(bits, 0, voice_bits);
        return false;
    }
    for (unsigned i = 0; i < voice_bits; ++i) {
        if (bits[i] > 1) {
            memset(bits, 0, voice_bits);
            return false;
        }
    }
    return true;
}

bool Codec::decode(const uint8_t bits[voice_bits], int16_t pcm[pcm_samples]) {
    if (!pcm) {
        return false;
    }
    if (!bits || !(capabilities() & HT_AMBE_CAP_DECODE)) {
        memset(pcm, 0, pcm_samples * sizeof(int16_t));
        return false;
    }
    for (unsigned i = 0; i < voice_bits; ++i) {
        if (bits[i] > 1) {
            memset(pcm, 0, pcm_samples * sizeof(int16_t));
            return false;
        }
    }
    if (api_->decode(state_, bits, pcm) != HT_AMBE_CODEC_OK) {
        memset(pcm, 0, pcm_samples * sizeof(int16_t));
        return false;
    }
    return true;
}
} // namespace fusion
} // namespace ht
