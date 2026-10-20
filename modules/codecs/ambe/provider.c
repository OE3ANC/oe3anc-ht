// SPDX-License-Identifier: GPL-3.0-or-later
#include <ht/ambe_codec.h>
#include <ht/codec_image.h>
#include <stddef.h>
#ifdef CONFIG_HT_AMBE_CODEC_FLASH
#include <zephyr/init.h>
#include <zephyr/devicetree.h>
#include <zephyr/sys/util.h>
BUILD_ASSERT(DT_REG_ADDR(DT_NODELABEL(flash0)) + HT_CODEC_IMAGE_OFFSET ==
             HT_CODEC_IMAGE_ADDRESS);
BUILD_ASSERT(DT_REG_ADDR(DT_NODELABEL(codec_partition)) == HT_CODEC_IMAGE_OFFSET);
BUILD_ASSERT(DT_REG_SIZE(DT_NODELABEL(codec_partition)) == HT_CODEC_IMAGE_SLOT_SIZE);
BUILD_ASSERT(sizeof(struct ht_ambe_codec_api) == HT_CODEC_IMAGE_API_SIZE);
static const struct ht_ambe_codec_api *installed;
static int codec_boot(const struct device *unused) {
    (void)unused;
    const uint8_t *image = (const uint8_t *)HT_CODEC_IMAGE_ADDRESS;
    if (ht_codec_image_valid(image, HT_CODEC_IMAGE_SLOT_SIZE)) {
        installed = (const struct ht_ambe_codec_api *)(image + HT_CODEC_IMAGE_HEADER_SIZE);
    }
    return 0; // Missing/incompatible codec is an optional capability, never a boot fault.
}
SYS_INIT(codec_boot, APPLICATION, 50);
#endif

const struct ht_ambe_codec_api *ht_ambe_codec_provider(void) {
#ifdef CONFIG_HT_AMBE_CODEC_FLASH
    return installed;
#else
    return NULL;
#endif
}
