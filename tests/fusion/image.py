#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the boot parser without executing optional native code."""
import ctypes
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib
ROOT = Path(__file__).resolve().parents[2]

def checksum(image):
    image[32:36] = bytes(4)
    struct.pack_into('<I', image, 32, zlib.crc32(image))
    return image

with tempfile.TemporaryDirectory() as directory:
    library = Path(directory)/'image.so'
    subprocess.run([os.environ.get('CC', 'cc'), '-shared', '-fPIC', '-std=c99', '-Wall',
                    '-Wextra', '-Werror', '-I'+str(ROOT/'include'),
                    str(ROOT/'modules/codecs/ambe/image.c'), '-o', str(library)], check=True)
    api = ctypes.CDLL(str(library)).ht_codec_image_valid
    api.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
    api.restype = ctypes.c_bool
    def valid(image, available=None):
        data = (ctypes.c_uint8*len(image)).from_buffer_copy(image)
        return api(data, len(image) if available is None else available)
    image = bytearray(128)
    image[:64] = struct.pack('<8s7I28x', b'HTCODEC\0', 1, 0x43363201, 1, 128,
                            0x18200000, 64, 0)
    struct.pack_into('<12I', image, 64, 1, 48, 3, 8000, 160, 49, 4096, 8,
                     *([0x18200071]*4))
    checksum(image)
    assert valid(image)
    assert valid(image+bytes(4096))  # Boot receives the whole slot, not just the file.
    assert not api(None, 0x100000)
    for length in range(len(image)):
        assert not valid(image[:length])
    for offset, value in [(8,2),(12,0),(16,2),(20,0x100001),(20,111),(24,0x18000000),
                          (28,68),(36,1),(64,2),(68,52),(72,0),(72,4),(76,16000),
                          (80,320),(84,48),(88,65537),(92,3),(92,512),
                          (96,0),(96,0x18200070),(96,0x18200041),(96,0x18200081),
                          (100,0),(104,0),(108,0)]:
        bad = bytearray(image)
        struct.pack_into('<I', bad, offset, value)
        checksum(bad)
        assert not valid(bad), (offset,value)
    for offset in range(len(image)):
        bad = bytearray(image)
        bad[offset] ^= 1
        assert not valid(bad), offset
    for caps in (1,2):
        partial = bytearray(image)
        struct.pack_into('<I', partial, 72, caps)
        struct.pack_into('<I', partial, 108 if caps == 1 else 104, 0)
        assert valid(checksum(partial))
    if len(sys.argv) > 1:
        assert valid(Path(sys.argv[1]).read_bytes()), 'supplied image rejected'
    print('PASS codec image: valid/absent/truncated/corrupt/target/ABI/bounds/capabilities')
