// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define HT_CODEC_IMAGE_HEADER_SIZE 64u
#define HT_CODEC_IMAGE_API_SIZE 48u
#define HT_CODEC_IMAGE_TARGET 0x43363201u
#define HT_CODEC_IMAGE_ADDRESS 0x18200000u
#define HT_CODEC_IMAGE_OFFSET 0x200000u
#define HT_CODEC_IMAGE_SLOT_SIZE 0x100000u
/* Pure bounded parser; no image code executes during validation. The caller
 * supplies the available bytes (whole flash slot at boot, exact file in tools).
 * CRC covers total_size bytes, treating the checksum field at byte 32 as zero.
 */
bool ht_codec_image_valid(const uint8_t *image, size_t available);
#ifdef __cplusplus
}
#endif
