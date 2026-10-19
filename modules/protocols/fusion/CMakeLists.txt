# SPDX-License-Identifier: GPL-3.0-or-later
zephyr_library_named(ht_fusion)
zephyr_library_sources(frames.cpp modem.cpp codec.cpp vendor/mmdvm/YSFConvolution.cpp)
zephyr_library_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions>
  $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)

if(CONFIG_BOARD_C62)
  zephyr_library_compile_options(-fstack-usage)
endif()

add_subdirectory(../../codecs/ambe ${CMAKE_CURRENT_BINARY_DIR}/ambe)
