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
flags = ['-O2', '-g', '-Wall', '-Wextra', '-Wno-unused-parameter',
         '-I'+str(ROOT/'include')]
if os.environ.get('FUSION_SANITIZE'):
    flags += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
sources = [SRC/'frames.cpp', SRC/'modem.cpp', SRC/'vendor/mmdvm/YSFConvolution.cpp',
           ROOT/'tests/fusion/main.cpp']
subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++14', *flags, *map(str, sources),
                '-o', str(BUILD/'test_fusion')], check=True)
subprocess.run([str(BUILD/'test_fusion'), str(ROOT/'tests/fusion/reference.hex')], check=True)
subprocess.run([os.environ.get('CC', 'cc'), '-std=c99', *flags, '-c',
                str(ROOT/'modules/codecs/ambe/provider.c'), '-o', str(BUILD/'provider.o')], check=True)
subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++14', *flags,
                str(SRC/'codec.cpp'), str(ROOT/'tests/fusion/codec_api.cpp'),
                str(BUILD/'provider.o'), '-o', str(BUILD/'test_codec_api')], check=True)
subprocess.run([str(BUILD/'test_codec_api')], check=True)
subprocess.run([os.environ.get('PYTHON', 'python3'), str(ROOT/'tests/fusion/image.py')], check=True)
