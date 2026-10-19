// SPDX-License-Identifier: GPL-3.0-or-later
#include <ht/ambe_codec.h>
#include <stddef.h>
#include <string.h>

#ifdef CONFIG_HT_AMBE_CODEC_BUILTIN
#include "ambe_state.h"

struct codec_state {
    struct ambe_encoder encoder;
    struct ambe_decoder decoder;
};

static void reset(void *memory) {
    struct codec_state *state = memory;
    ambe_encoder_reset(&state->encoder);
    ambe_decoder_reset(&state->decoder);
}

static int32_t init(void *memory) {
    struct codec_state *state = memory;
    memset(state, 0, sizeof(*state));
    // Matches the verified C62 implementation: bound unvoiced synthesis cost.
    ambe_decoder_set_uvquality(&state->decoder, 1);
    reset(memory);
    return HT_AMBE_CODEC_OK;
}

static int32_t encode(void *memory, const int16_t *pcm, uint8_t *bits) {
    struct codec_state *state = memory;
    ambe_frame_info info = {0};
    return ambe_encode_bits(&state->encoder, pcm, bits, &info) == 0 ?
        HT_AMBE_CODEC_OK : HT_AMBE_CODEC_FAILED;
}

static int32_t decode(void *memory, const uint8_t *bits, int16_t *pcm) {
    struct codec_state *state = memory;
    ambe_frame_info info = {0};
    int result = ambe_decode_bits(&state->decoder, bits, pcm, &info);
    if (result < 0) {
        return HT_AMBE_CODEC_FAILED;
    }
    if (info.type == AMBE_FRAME_TONE || info.type == AMBE_FRAME_ERASURE) {
        return HT_AMBE_CODEC_UNSUPPORTED_FRAME;
    }
    return HT_AMBE_CODEC_OK;
}

// offsetof obtains the C99-compatible alignment of the entire state.
struct aligned_state { char prefix; struct codec_state state; };
static const struct ht_ambe_codec_api api = {
    HT_AMBE_CODEC_ABI_VERSION, sizeof(struct ht_ambe_codec_api),
    HT_AMBE_CAP_ENCODE | HT_AMBE_CAP_DECODE,
    HT_AMBE_CODEC_SAMPLE_RATE, HT_AMBE_CODEC_PCM_SAMPLES, HT_AMBE_CODEC_VOICE_BITS,
    sizeof(struct codec_state), offsetof(struct aligned_state, state),
    init, reset, encode, decode,
};
#endif

const struct ht_ambe_codec_api *ht_ambe_codec_builtin(void) {
#ifdef CONFIG_HT_AMBE_CODEC_BUILTIN
    return &api;
#else
    return NULL;
#endif
}
