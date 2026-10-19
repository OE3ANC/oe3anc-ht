# SPDX-License-Identifier: GPL-3.0-or-later
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(ht_fusion_mode_tests LANGUAGES C CXX)
target_sources(app PRIVATE src/main.cpp)

# Native tests inject timing/backpressure at the existing public boundaries.
zephyr_ld_options(
  -Wl,--wrap=_ZN2ht6fusion5Codec6decodeEPKhPs
  -Wl,--wrap=_ZN2ht6fusion5Codec6encodeEPKsPh
  -Wl,--wrap=_ZN2ht11audio_writeENS_12AudioSessionENS_11AudioOutputEPKsmj)
