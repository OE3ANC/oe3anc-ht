// SPDX-License-Identifier: GPL-3.0-or-later
/* Synthetic native-test provider: exercises PCM transport, never voice quality. */
#include <ht/ambe_codec.h>
#include <string.h>

static int32_t init(void *state) {
    memset(state, 0, 4);
    return HT_AMBE_CODEC_OK;
}

static void reset(void *state) {
    (void)init(state);
}

static int32_t encode(void *state, const int16_t *pcm, uint8_t *bits) {
    (void)state;
    for (unsigned i = 0; i < 49; ++i) {
        bits[i] = pcm[i] >= 0;
    }
    return HT_AMBE_CODEC_OK;
}

static int32_t decode(void *state, const uint8_t *bits, int16_t *pcm) {
    (void)state;
    for (unsigned i = 0; i < 160; ++i) {
        pcm[i] = bits[i % 49] ? 100 : -100;
    }
    return HT_AMBE_CODEC_OK;
}

static const struct ht_ambe_codec_api api = {
    1, sizeof(struct ht_ambe_codec_api), 3, 8000, 160, 49, 4, 4,
    init, reset, encode, decode,
};

const struct ht_ambe_codec_api *ht_ambe_codec_provider(void) {
    return &api;
}
