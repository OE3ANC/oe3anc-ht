// SPDX-License-Identifier: GPL-3.0-or-later
#include <ht/fusion_codec.hpp>
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>


using ht::fusion::Codec;
static unsigned calls;
static int32_t init(void *state) {
    assert(reinterpret_cast<uintptr_t>(state) % 64 == 0);
    ++calls;
    return HT_AMBE_CODEC_OK;
}
static int32_t fail_init(void *) {
    return HT_AMBE_CODEC_FAILED;
}
static void reset(void *) {
    ++calls;
}
static int32_t encode(void *, const int16_t *, uint8_t *bits) {
    ++calls;
    memset(bits, 1, HT_AMBE_CODEC_VOICE_BITS);
    return HT_AMBE_CODEC_OK;
}
static int32_t bad_encode(void *, const int16_t *, uint8_t *bits) {
    memset(bits, 2, HT_AMBE_CODEC_VOICE_BITS);
    return HT_AMBE_CODEC_OK;
}
static int32_t decode(void *, const uint8_t *, int16_t *pcm) {
    ++calls;
    for (unsigned i = 0; i < HT_AMBE_CODEC_PCM_SAMPLES; ++i) {
        pcm[i] = 123;
    }
    return HT_AMBE_CODEC_OK;
}
static int32_t fail_decode(void *state, const uint8_t *bits, int16_t *pcm) {
    decode(state, bits, pcm);
    return HT_AMBE_CODEC_UNSUPPORTED_FRAME;
}

int main() {
    const ht_ambe_codec_api valid = {
        HT_AMBE_CODEC_ABI_VERSION, sizeof(ht_ambe_codec_api),
        HT_AMBE_CAP_ENCODE | HT_AMBE_CAP_DECODE,
        8000, 160, 49, 128, 64, init, reset, encode, decode,
    };
    Codec codec;
    int16_t pcm[160] = {};
    uint8_t bits[49] = {};
    assert(!codec.init(nullptr) && codec.error() == -ENODEV);
    assert(!codec.available() && !codec.capabilities());
    pcm[0] = 100;
    assert(!codec.decode(bits, pcm) && pcm[0] == 0);
    assert(!codec.encode(pcm, bits));
    ht_ambe_codec_api api = valid;
    api.abi_version++;
    assert(!codec.init(&api) && codec.error() == -EPROTONOSUPPORT);
    api = valid;
    api.struct_size--;
    assert(!codec.init(&api) && codec.error() == -EPROTONOSUPPORT);
    for (unsigned field = 0; field < 10; ++field) {
        api = valid;
        switch (field) {
        case 0:
            api.capabilities = 4;
            break;
        case 1:
            api.sample_rate = 48000;
            break;
        case 2:
            api.pcm_samples = 159;
            break;
        case 3:
            api.voice_bits = 48;
            break;
        case 4:
            api.state_size = 65537;
            break;
        case 5:
            api.state_alignment = 3;
            break;
        case 6:
            api.init = nullptr;
            break;
        case 7:
            api.reset = nullptr;
            break;
        case 8:
            api.encode = nullptr;
            break;
        case 9:
            api.decode = nullptr;
            break;
        }
        assert(!codec.init(&api) && codec.error() == -EINVAL);
    }
    api = valid;
    api.init = fail_init;
    assert(!codec.init(&api) && codec.error() == -EIO);
    api = valid;
    assert(codec.init(&api) && codec.error() == 0 && codec.available());
    unsigned before = calls;
    assert(codec.init(&api) && calls == before);
    assert(codec.encode(pcm, bits) && bits[48] == 1);
    assert(codec.decode(bits, pcm) && pcm[159] == 123);
    before = calls;
    bits[0] = 2;
    assert(!codec.decode(bits, pcm) && calls == before && pcm[159] == 0);
    codec.reset();
    assert(calls == before + 1);
    assert(!codec.init(nullptr));
    api = valid;
    api.capabilities = HT_AMBE_CAP_DECODE;
    api.encode = nullptr;
    assert(codec.init(&api));
    assert(codec.capabilities() == HT_AMBE_CAP_DECODE);
    assert(!codec.encode(pcm, bits));
    assert(codec.decode(bits, pcm));
    assert(!codec.init(nullptr));
    api = valid;
    api.capabilities = HT_AMBE_CAP_ENCODE;
    api.decode = nullptr;
    assert(codec.init(&api) && !codec.decode(bits, pcm));
    assert(!codec.init(nullptr));
    api = valid;
    api.encode = bad_encode;
    api.decode = fail_decode;
    assert(codec.init(&api));
    assert(!codec.encode(pcm, bits) && bits[0] == 0);
    assert(!codec.decode(bits, pcm) && pcm[0] == 0 && pcm[159] == 0);
    assert(!codec.init(nullptr));

    assert(!ht_ambe_codec_provider());
    assert(!codec.init() && codec.error() == -ENODEV);
    puts("PASS codec ABI validation and absent provider");

}
