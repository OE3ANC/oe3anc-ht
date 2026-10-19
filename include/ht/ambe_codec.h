// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HT_AMBE_CODEC_ABI_VERSION 1u
#define HT_AMBE_CAP_ENCODE 1u
#define HT_AMBE_CAP_DECODE 2u
#define HT_AMBE_CODEC_PCM_SAMPLES 160u
#define HT_AMBE_CODEC_VOICE_BITS 49u
#define HT_AMBE_CODEC_SAMPLE_RATE 8000u

/* Status values are independent of OS errno. All callbacks are synchronous,
 * single-owner, allocation-free and may not retain PCM/bit buffer pointers.
 * Raw AMBE+2 2450 payload is 49 bytes in wire order, each either 0 or 1.
 * PCM is signed 16-bit mono, 160 samples at 8 kHz. No framing/FEC or gain here.
 * The host owns suitably aligned state until its last callback completes.
 * init fully constructs state; reset restores stream history without allocation.
 * Providers need no destructor and must not acquire external resources.
 * This is a native ABI: architecture, endianness and calling convention must
 * also match. It is not an on-disk binary format or a sandbox boundary.
 */
enum ht_ambe_codec_result {
    HT_AMBE_CODEC_OK = 0,
    HT_AMBE_CODEC_INVALID = -1,
    HT_AMBE_CODEC_UNSUPPORTED_FRAME = -2,
    HT_AMBE_CODEC_FAILED = -3,
};

struct ht_ambe_codec_api {
    uint32_t abi_version;
    uint32_t struct_size;
    uint32_t capabilities;
    uint32_t sample_rate;
    uint32_t pcm_samples;
    uint32_t voice_bits;
    uint32_t state_size;
    uint32_t state_alignment;
    int32_t (*init)(void *state);
    void (*reset)(void *state);
    int32_t (*encode)(void *state, const int16_t *pcm, uint8_t *bits);
    int32_t (*decode)(void *state, const uint8_t *bits, int16_t *pcm);
};

/* Linked-in provider only. Returns NULL when excluded from the build. */
const struct ht_ambe_codec_api *ht_ambe_codec_builtin(void);

#ifdef __cplusplus
}
#endif
