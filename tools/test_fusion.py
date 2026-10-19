#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Build/run portable Fusion fixtures, modem impairments and AMBE smoke tests."""
from pathlib import Path
import os
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build/fusion/native'
BUILD.mkdir(parents=True, exist_ok=True)
SRC = ROOT / 'modules/protocols/fusion'
flags = ['-O2', '-g', '-Wall', '-Wextra', '-Wno-unused-parameter', '-ffunction-sections',
         '-fdata-sections', '-DCONFIG_HT_AMBE_CODEC_BUILTIN=1', '-I'+str(ROOT/'include'), '-I'+str(SRC/'vendor/baocoder/include'),
         '-I'+str(SRC/'vendor/baocoder/src')]
if os.environ.get('FUSION_SANITIZE'):
    flags += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
objects = []
for source in [*sorted((SRC/'vendor/baocoder/src').glob('*.c')),
               ROOT/'modules/codecs/ambe/builtin.c']:
    obj = BUILD / (source.stem + '.o')
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c99', *flags, '-c', str(source), '-o', str(obj)], check=True)
    objects.append(str(obj))
sources = [SRC/'frames.cpp', SRC/'modem.cpp', SRC/'codec.cpp', SRC/'vendor/mmdvm/YSFConvolution.cpp', ROOT/'tests/fusion/main.cpp']
subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++14', *flags, *map(str, sources), *objects,
                '-Wl,--gc-sections', '-lm', '-o', str(BUILD/'test_fusion')], check=True)
subprocess.run([str(BUILD/'test_fusion'), str(ROOT/'tests/fusion/reference.hex')], check=True)

# ABI validation and exact adapter/vendor equivalence; then build the same host
# wrapper with no vendor objects to exercise the genuinely absent provider.
abi_sources = [SRC/'codec.cpp', ROOT/'tests/fusion/codec_api.cpp']
subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++14', *flags,
                *map(str, abi_sources), *objects, '-Wl,--gc-sections', '-lm',
                '-o', str(BUILD/'test_codec_api')], check=True)
subprocess.run([str(BUILD/'test_codec_api')], check=True)
no_codec_flags = [f for f in flags if f != '-DCONFIG_HT_AMBE_CODEC_BUILTIN=1']
subprocess.run([os.environ.get('CC', 'cc'), '-std=c99', *no_codec_flags, '-c',
                str(ROOT/'modules/codecs/ambe/builtin.c'), '-o',
                str(BUILD/'no_codec.o')], check=True)
subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++14', *no_codec_flags,
                *map(str, abi_sources), str(BUILD/'no_codec.o'), '-Wl,--gc-sections',
                '-o', str(BUILD/'test_no_codec')], check=True)
subprocess.run([str(BUILD/'test_no_codec')], check=True)
