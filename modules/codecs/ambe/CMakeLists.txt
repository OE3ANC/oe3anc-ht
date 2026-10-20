# SPDX-License-Identifier: GPL-3.0-or-later
zephyr_library_named(ht_ambe_codec)
zephyr_library_sources(image.c)
if(CONFIG_HT_AMBE_CODEC_TEST_PROVIDER)
  zephyr_library_sources(${CMAKE_CURRENT_SOURCE_DIR}/../../../tests/fusion/mock_codec.c)
else()
  zephyr_library_sources(provider.c)
endif()
