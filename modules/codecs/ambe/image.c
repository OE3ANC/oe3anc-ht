// SPDX-License-Identifier: GPL-3.0-or-later
#include <ht/ambe_codec.h>
#include <ht/codec_image.h>
#include <string.h>

static uint32_t word(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}

bool ht_codec_image_valid(const uint8_t *image, size_t available) {
    const uint32_t start = HT_CODEC_IMAGE_HEADER_SIZE + HT_CODEC_IMAGE_API_SIZE;
    if (!image || available < start || memcmp(image, "HTCODEC\0", 8) ||
        word(image + 8) != 1 || word(image + 12) != HT_CODEC_IMAGE_TARGET ||
        word(image + 16) != HT_AMBE_CODEC_ABI_VERSION ||
        word(image + 24) != HT_CODEC_IMAGE_ADDRESS ||
        word(image + 28) != HT_CODEC_IMAGE_HEADER_SIZE) {
        return false;
    }
    const uint32_t size = word(image + 20);
    if (size < start || size > available || size > HT_CODEC_IMAGE_SLOT_SIZE) {
        return false;
    }
    for (unsigned i = 36; i < HT_CODEC_IMAGE_HEADER_SIZE; ++i) {
        if (image[i]) {
            return false;
        }
    }
    uint32_t crc = UINT32_MAX;
    for (uint32_t i = 0; i < size; ++i) {
        crc ^= i >= 32 && i < 36 ? 0 : image[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
        }
    }
    if (~crc != word(image + 32)) {
        return false;
    }
    const uint8_t *api = image + HT_CODEC_IMAGE_HEADER_SIZE;
    const uint32_t caps = word(api + 8), state = word(api + 24), align = word(api + 28);
    if (word(api) != HT_AMBE_CODEC_ABI_VERSION || word(api + 4) != HT_CODEC_IMAGE_API_SIZE ||
        !caps || (caps & ~3u) || word(api + 12) != HT_AMBE_CODEC_SAMPLE_RATE ||
        word(api + 16) != HT_AMBE_CODEC_PCM_SAMPLES || word(api + 20) != HT_AMBE_CODEC_VOICE_BITS ||
        !state || state > 65536 || !align || align > 256 || (align & (align - 1u))) {
        return false;
    }
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t entry = word(api + 32 + i * 4);
        const bool required = i < 2 || (caps & (1u << (i - 2)));
        if (!entry && !required) {
            continue;
        }
        const uint32_t address = entry & ~1u;
        if (!(entry & 1u) || address < HT_CODEC_IMAGE_ADDRESS + start ||
            address >= HT_CODEC_IMAGE_ADDRESS + size) {
            return false;
        }
    }
    return true;
}
