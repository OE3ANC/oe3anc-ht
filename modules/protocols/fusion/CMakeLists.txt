# SPDX-License-Identifier: GPL-3.0-or-later
zephyr_library_named(ht_fusion)
zephyr_library_sources(frames.cpp modem.cpp codec.cpp vendor/mmdvm/YSFConvolution.cpp)
zephyr_library_include_directories(vendor/baocoder/include vendor/baocoder/src)
zephyr_library_sources(
  vendor/baocoder/src/golay.c
  vendor/baocoder/src/ambe_basop.c
  vendor/baocoder/src/ambe_fft.c
  vendor/baocoder/src/ambe_encode_params.c
  vendor/baocoder/src/ambe_fec.c
  vendor/baocoder/src/ambe_params.c
  vendor/baocoder/src/ambe_synth.c
  vendor/baocoder/src/ambe_tables_fw.c
  vendor/baocoder/src/ambe_decoder.c
  vendor/baocoder/src/ambe_analysis.c
  vendor/baocoder/src/ambe_subband.c
  vendor/baocoder/src/ambe_encoder.c)
zephyr_library_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
  $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)

if(CONFIG_BOARD_C62)
  zephyr_library_compile_options(-fstack-usage)
endif()
