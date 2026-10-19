# SPDX-License-Identifier: GPL-3.0-or-later
zephyr_library_named(ht_ambe_codec)
zephyr_library_sources(builtin.c)
if(CONFIG_HT_AMBE_CODEC_BUILTIN)
  set(BAOCODER ${CMAKE_CURRENT_SOURCE_DIR}/../../protocols/fusion/vendor/baocoder)
  zephyr_library_include_directories(${BAOCODER}/include ${BAOCODER}/src)
  zephyr_library_sources(
    ${BAOCODER}/src/golay.c
    ${BAOCODER}/src/ambe_basop.c
    ${BAOCODER}/src/ambe_fft.c
    ${BAOCODER}/src/ambe_encode_params.c
    ${BAOCODER}/src/ambe_fec.c
    ${BAOCODER}/src/ambe_params.c
    ${BAOCODER}/src/ambe_synth.c
    ${BAOCODER}/src/ambe_tables_fw.c
    ${BAOCODER}/src/ambe_decoder.c
    ${BAOCODER}/src/ambe_analysis.c
    ${BAOCODER}/src/ambe_subband.c
    ${BAOCODER}/src/ambe_encoder.c)
endif()
if(CONFIG_BOARD_C62)
  zephyr_library_compile_options(-fstack-usage)
endif()
