#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Regenerate independent wire fixtures using pinned upstream implementations.
Usage: python3 tests/fusion/generate_reference.py
Requires the reference clones under build/fusion, never network in normal tests.
"""
from pathlib import Path
import subprocess
import re

ROOT = Path(__file__).resolve().parents[2]
HOST = ROOT / 'build/fusion/MMDVMHost'
DROID = ROOT / 'build/fusion/DroidStar'
BUILD = ROOT / 'build/fusion/reference'
BUILD.mkdir(parents=True, exist_ok=True)
for path, sha in [(HOST, '9384d683c9993f67af52b062b1bf9d4df11b6446'),
                  (DROID, 'becf1dede57c4a70a865e9cb4cac9247e505599a')]:
    assert subprocess.check_output(['git', '-C', str(path), 'rev-parse', 'HEAD'], text=True).strip() == sha
s = (DROID / 'ysf.cpp').read_text()
# Extract exact scramble, voice generation, and data-channel encoder statements.
voice = s[s.index('void YSF::ysf_scramble('):s.index('void YSF::writeVDMode2Data(')]
data = s[s.index('void YSF::writeVDMode2Data('):s.index('void YSF::writeVDMode2Data(') + 3000]
data = data[:data.index('\tuint8_t* p1 = data;')]
data += '''
    for (unsigned i = 0; i < 5; ++i) {
        memcpy(data + 18*i, bytes + 5*i, 5);
    }
}
'''
constants = ''
for name in ['WHITENING_DATA', 'INTERLEAVE_TABLE_5_20']:
    constants += re.search(r'const [^;]+?\b' + name + r'\[\] = \{.*?\};', s, re.S).group() + '\n'
source = r'''
// Fixture harness only. Extracted algorithms retain upstream GPL attribution;
// DroidStar: Copyright 2019-2021 Doug McLain, GPL-3.0-or-later.
#include <cstdio>
#include <cstring>
#include <cstdint>
#define private public
#include "YSFFICH.h"
#undef private
#include "YSFPayload.h"
#include "YSFConvolution.h"
#include "YSFDefines.h"
#include "CRC.h"
#define READ_BIT(p,i) (p[(i)>>3] & (0x80 >> ((i)&7)))
#define WRITE_BIT(p,i,b) p[(i)>>3] = (b) ? (p[(i)>>3] | (0x80 >> ((i)&7))) : (p[(i)>>3] & ~(0x80 >> ((i)&7)))
class YSF {
public:
    uint8_t m_vch[13];
    void ysf_scramble(uint8_t*, int);
    void generate_vch_vd2(const uint8_t*);
    void writeVDMode2Data(uint8_t*, const uint8_t*);
};
'''+constants+voice+data+r'''
int main() {
    for (unsigned kind = 0; kind < 3; ++kind) {
        for (unsigned fn = 0; fn < (kind == 1 ? 7 : 1); ++fn) {
            uint8_t frame[120] = {};
            memcpy(frame, YSF_SYNC_BYTES, 5);
            CYSFFICH fich;
            fich.m_fich[0] = (kind << 6) | 0x20;
            fich.m_fich[1] = (fn << 3) | 6;
            fich.m_fich[2] = 2;
            fich.m_fich[3] = 42;
            fich.encode(frame);
            if (kind != 1) {
                CYSFPayload payload;
                payload.writeHeader(frame, (const uint8_t*)"ALL       N0CALL    ",
                    (const uint8_t*)"N0CALL    N0CALL    ");
            } else {
                YSF ysf;
                uint8_t data[10] = {};
                if (fn == 0) memcpy(data, "ALL       ", 10);
                if (fn >= 1 && fn <= 3) memcpy(data, "N0CALL    ", 10);
                if (fn == 4 || fn == 5) memset(data, ' ', 10);
                ysf.writeVDMode2Data(frame, data);
                for (unsigned block = 0; block < 5; ++block) {
                    uint8_t bits[49];
                    for (unsigned i = 0; i < 49; ++i) bits[i] = ((i*13 + block*7) % 17) < 8;
                    ysf.generate_vch_vd2(bits);
                    memcpy(frame + 35 + block*18, ysf.m_vch, 13);
                }
            }
            for (unsigned i = 0; i < 120; ++i) printf("%02x", frame[i]);
            puts("");
        }
    }
}
'''
(BUILD / 'reference.cpp').write_text(source)
files = ['YSFFICH.cpp', 'YSFPayload.cpp', 'YSFConvolution.cpp', 'CRC.cpp', 'Golay24128.cpp', 'AMBEFEC.cpp', 'Utils.cpp']
(BUILD/'log_stub.h').write_text('#include <ctime>\n#define LOG_H\nvoid Log(unsigned, const char*, ...);\n')
subprocess.run(['g++', '-include', str(BUILD/'log_stub.h'), '-std=c++14', '-O2', '-ffunction-sections', '-fdata-sections',
                '-Wl,--gc-sections', '-I'+str(HOST), str(BUILD/'reference.cpp'),
                *[str(HOST/f) for f in files], '-o', str(BUILD/'reference')], check=True)
output = subprocess.check_output([str(BUILD/'reference')])
(ROOT/'tests/fusion/reference.hex').write_bytes(output)
print('Generated9 frames with upstream FICH/header and DroidStar DN2 voice/data.')
