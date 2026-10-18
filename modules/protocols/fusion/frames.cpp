/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Fusion layouts/FEC adapted from MMDVMHost YSFFICH.cpp and YSFPayload.cpp,
 * Copyright (C) 2016-2025 Jonathan Naylor G4KLX, GPL-2.0-or-later.
 * Raw AMBE placement cross-checked against DroidStar generate_vch_vd2.
 * See README.md for pinned references.
 */
#include <ht/fusion.hpp>
#include "vendor/mmdvm/YSFConvolution.h"
#include <string.h>

namespace ht {
namespace fusion {
namespace {
#include "vendor/mmdvm/golay_table.inc"
constexpr uint8_t sync[] = {0xd4, 0x71, 0xc9, 0x63, 0x4d};
constexpr uint8_t whitening[] = {0x93, 0xd7, 0x51, 0x21, 0x9c, 0x2f, 0x6c, 0xd0, 0xef, 0x0f,
                                 0xf8, 0x3d, 0xf1, 0x73, 0x20, 0x94, 0xed, 0x1e, 0x7c, 0xd8};

bool bit(const uint8_t *p, unsigned n) {
    return (p[n / 8] >> (7 - n % 8)) & 1;
}

void set(uint8_t *p, unsigned n, bool value) {
    const uint8_t mask = 0x80 >> (n % 8);
    p[n / 8] = (p[n / 8] & ~mask) | (value ? mask : 0);
}

unsigned weight(uint32_t n) {
    unsigned count = 0;
    while (n) {
        count += n & 1;
        n >>= 1;
    }
    return count;
}

uint32_t syndrome(uint32_t word) {
    for (int n = 22; n >= 11; --n) {
        if (word & (1u << n)) {
            word ^= 0xc75u << (n - 11);
        }
    }
    return word;
}

uint32_t golay(uint32_t data) {
    uint32_t word = (data << 11) | syndrome(data << 11);
    return (word << 1) | (weight(word) & 1);
}

bool ungolay(uint32_t word, uint32_t &data) {
    const uint32_t corrected = word ^ (DECODING_TABLE_23127[syndrome(word >> 1)] << 1);
    data = corrected >> 12;
    // Extended Golay guarantees correction up to three bits. Reject distance4.
    return weight(word ^ golay(data)) <= 3;
}

uint16_t crc(const uint8_t *p, unsigned n) {
    uint16_t value = 0;
    for (unsigned i = 0; i < n; ++i) {
        value ^= uint16_t(p[i]) << 8;
        for (unsigned j = 0; j < 8; ++j) {
            value = (value << 1) ^ ((value & 0x8000) ? 0x1021 : 0);
        }
    }
    return ~value;
}

void append_crc(uint8_t *p, unsigned size) {
    const uint16_t value = crc(p, size);
    p[size] = value >> 8;
    p[size + 1] = value;
}

bool valid_crc(const uint8_t *p, unsigned size) {
    return crc(p, size) == ((uint16_t(p[size]) << 8) | p[size + 1]);
}

// Both DCH sizes and FICH use a 20-row dibit matrix (5 or9 columns).
void channel_encode(const uint8_t *raw, unsigned bits, unsigned columns, uint8_t *wire) {
    uint8_t convolved[45] = {};
    CYSFConvolution conv;
    conv.encode(raw, convolved, bits);
    for (unsigned i = 0; i < bits; ++i) {
        const unsigned n = (i % columns) * 40 + (i / columns) * 2;
        set(wire, n, bit(convolved, i * 2));
        set(wire, n + 1, bit(convolved, i * 2 + 1));
    }
}

void channel_decode(const uint8_t *wire, unsigned bits, unsigned columns, uint8_t *raw) {
    CYSFConvolution conv;
    for (unsigned i = 0; i < bits; ++i) {
        const unsigned n = (i % columns) * 40 + (i / columns) * 2;
        conv.decode(bit(wire, n), bit(wire, n + 1));
    }
    conv.chainback(raw, bits - 4);
}

void fich_encode(const Metadata &m, uint8_t *wire) {
    uint8_t raw[6] = {uint8_t((unsigned(m.kind) << 6) | 0x20),
                      uint8_t((m.number << 3) | m.total),
                      0x02,
                      m.dgid,
                      0,
                      0};
    append_crc(raw, 4);
    uint8_t protected_bits[13] = {};
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t data = 0;
        for (unsigned j = 0; j < 12; ++j) {
            data = (data << 1) | bit(raw, i * 12 + j);
        }
        const uint32_t word = golay(data);
        for (unsigned j = 0; j < 24; ++j) {
            set(protected_bits, i * 24 + j, word & (1u << (23 - j)));
        }
    }
    channel_encode(protected_bits, 100, 5, wire);
}

bool fich_decode(const uint8_t *wire, Metadata &m) {
    uint8_t protected_bits[13] = {}, raw[6] = {};
    channel_decode(wire, 100, 5, protected_bits);
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t word = 0, data = 0;
        for (unsigned j = 0; j < 24; ++j) {
            word = (word << 1) | bit(protected_bits, i * 24 + j);
        }
        if (!ungolay(word, data)) {
            return false;
        }
        for (unsigned j = 0; j < 12; ++j) {
            set(raw, i * 12 + j, data & (1u << (11 - j)));
        }
    }
    if (!valid_crc(raw, 4) || (raw[2] & 3) != 2 || (raw[0] >> 6) > 2 || (raw[3] & 127) > 99) {
        return false;
    }
    m.kind = static_cast<Kind>(raw[0] >> 6);
    m.number = (raw[1] >> 3) & 7;
    m.total = raw[1] & 7;
    m.dgid = raw[3] & 127;
    return m.number <= m.total;
}

bool callsign(const char *input, uint8_t *out) {
    if (!input || !input[0]) {
        return false;
    }
    unsigned i = 0;
    for (; i < 10 && input[i]; ++i) {
        if (input[i] < 32 || input[i] > 126) {
            return false;
        }
        out[i] = input[i];
    }
    if (i == 10 && input[i]) {
        return false;
    }
    for (; i < 10; ++i) {
        out[i] = ' ';
    }
    return true;
}

bool read_callsign(const uint8_t *p, char *out) {
    for (unsigned i = 0; i < 10; ++i) {
        if (p[i] < 32 || p[i] > 126) {
            return false;
        }
    }
    memcpy(out, p, 10);
    out[10] = 0;
    for (int i = 9; i >= 0 && out[i] == ' '; --i) {
        out[i] = 0;
    }
    return true;
}

void data_encode(const uint8_t *data, unsigned size, uint8_t *wire) {
    uint8_t raw[23] = {};
    for (unsigned i = 0; i < size; ++i) {
        raw[i] = data[i] ^ whitening[i];
    }
    append_crc(raw, size);
    channel_encode(raw, (size + 2) * 8 + 4, size == 10 ? 5 : 9, wire);
}

bool data_decode(const uint8_t *wire, unsigned size, uint8_t *data) {
    uint8_t raw[23] = {};
    channel_decode(wire, (size + 2) * 8 + 4, size == 10 ? 5 : 9, raw);
    if (!valid_crc(raw, size)) {
        return false;
    }
    for (unsigned i = 0; i < size; ++i) {
        data[i] = raw[i] ^ whitening[i];
    }
    return true;
}

void voice_encode(const uint8_t *voice, uint8_t *wire) {
    uint8_t raw[13] = {};
    for (unsigned i = 0; i < 27; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            set(raw, i * 3 + j, voice[i]);
        }
    }
    for (unsigned i = 27; i < 49; ++i) {
        set(raw, 81 + i - 27, voice[i]);
    }
    for (unsigned i = 0; i < 13; ++i) {
        raw[i] ^= whitening[i];
    }
    for (unsigned i = 0; i < 104; ++i) {
        set(wire, (i % 26) * 4 + i / 26, bit(raw, i));
    }
}

unsigned voice_decode(const uint8_t *wire, uint8_t *voice) {
    uint8_t raw[13] = {};
    for (unsigned i = 0; i < 104; ++i) {
        set(raw, i, bit(wire, (i % 26) * 4 + i / 26));
    }
    for (unsigned i = 0; i < 13; ++i) {
        raw[i] ^= whitening[i];
    }
    unsigned errors = 0;
    for (unsigned i = 0; i < 27; ++i) {
        const unsigned votes = bit(raw, i * 3) + bit(raw, i * 3 + 1) + bit(raw, i * 3 + 2);
        voice[i] = votes >= 2;
        errors += votes == 1 || votes == 2;
    }
    for (unsigned i = 27; i < 49; ++i) {
        voice[i] = bit(raw, 81 + i - 27);
    }
    return errors;
}
} // namespace

bool encode(Kind kind, const char *source, const char *destination, uint8_t dgid, uint8_t number,
            const Voice &voice, Frame &output) {
    uint8_t src[10], dst[10];
    if (unsigned(kind) > 2 || dgid > 99 || number > 6 || !callsign(source, src) ||
        !callsign(destination, dst)) {
        return false;
    }
    if (kind == Kind::Communication) {
        for (const auto &block : voice.bits) {
            for (uint8_t value : block) {
                if (value > 1) {
                    return false;
                }
            }
        }
    }
    Frame frame;
    memcpy(frame.bytes, sync, 5);
    Metadata metadata;
    metadata.kind = kind;
    metadata.dgid = dgid;
    metadata.number = kind == Kind::Communication ? number : 0;
    fich_encode(metadata, frame.bytes + 5);
    if (kind == Kind::Communication) {
        uint8_t data[10], channel[25] = {};
        memset(data, number == 6 ? 0 : ' ', 10);
        if (number == 0) {
            memcpy(data, dst, 10);
        }
        if (number >= 1 && number <= 3) {
            memcpy(data, src, 10);
        }
        data_encode(data, 10, channel);
        for (unsigned i = 0; i < 5; ++i) {
            memcpy(frame.bytes + 30 + i * 18, channel + i * 5, 5);
            voice_encode(voice.bits[i], frame.bytes + 35 + i * 18);
        }
    } else {
        uint8_t data[20], channels[2][45] = {};
        memcpy(data, dst, 10);
        memcpy(data + 10, src, 10);
        data_encode(data, 20, channels[0]);
        memcpy(data, src, 10);
        data_encode(data, 20, channels[1]);
        for (unsigned i = 0; i < 5; ++i) {
            for (unsigned j = 0; j < 2; ++j) {
                memcpy(frame.bytes + 30 + i * 18 + j * 9, channels[j] + i * 9, 9);
            }
        }
    }
    output = frame;
    return true;
}

bool decode(const Frame &frame, Metadata &metadata, Voice &voice) {
    Metadata m;
    Voice v;
    // Demodulator tolerates sync bit errors; normalize sync there before decode.
    if (memcmp(frame.bytes, sync, 5) || !fich_decode(frame.bytes + 5, m)) {
        return false;
    }
    if (m.kind == Kind::Communication) {
        uint8_t channel[25], data[10];
        for (unsigned i = 0; i < 5; ++i) {
            memcpy(channel + i * 5, frame.bytes + 30 + i * 18, 5);
            m.corrected_triplets += voice_decode(frame.bytes + 35 + i * 18, v.bits[i]);
        }
        m.voice_present = true;
        m.data_valid = data_decode(channel, 10, data);
        if (m.data_valid && m.number == 0) {
            m.destination_valid = read_callsign(data, m.destination);
        }
        if (m.data_valid && m.number == 1) {
            m.source_valid = read_callsign(data, m.source);
        }
    } else {
        uint8_t channels[2][45], data[2][20];
        for (unsigned i = 0; i < 5; ++i) {
            for (unsigned j = 0; j < 2; ++j) {
                memcpy(channels[j] + i * 9, frame.bytes + 30 + i * 18 + j * 9, 9);
            }
        }
        const bool first = data_decode(channels[0], 20, data[0]);
        const bool second = data_decode(channels[1], 20, data[1]);
        m.data_valid = first && second;
        if (first) {
            m.destination_valid = read_callsign(data[0], m.destination);
            m.source_valid = read_callsign(data[0] + 10, m.source);
        }
    }
    metadata = m;
    voice = v;
    return true;
}
} // namespace fusion
} // namespace ht
