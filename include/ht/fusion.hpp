// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>

namespace ht {
namespace fusion {
constexpr unsigned frame_bytes = 120;
constexpr unsigned voice_blocks = 5;
constexpr unsigned voice_bits = 49;
constexpr unsigned pcm_samples = 160;
enum class Kind : uint8_t { Header = 0, Communication = 1, Terminator = 2 };

struct Frame {
    uint8_t bytes[frame_bytes] = {};
};

// Unpacked AMBE 2450 bits, one 20 ms block each. No DMR FEC/framing.
struct Voice {
    uint8_t bits[voice_blocks][voice_bits] = {};
};

struct Metadata {
    Kind kind = Kind::Header;
    uint8_t number = 0;
    uint8_t total = 6;
    uint8_t dgid = 0;
    char source[11] = {};
    char destination[11] = {};
    bool source_valid = false;
    bool destination_valid = false;
    bool data_valid = false;
    bool voice_present = false;
    unsigned corrected_triplets = 0;
};

// Invalid arguments leave output untouched. Callsigns are 1..10 printable ASCII
// characters; padding on air is spaces. Group destination defaults to ALL.
bool encode(Kind kind, const char *source, const char *destination, uint8_t dgid, uint8_t number,
            const Voice &voice, Frame &output);
// Returns false for invalid sync/FICH, unsupported mode or invalid fields.
// DCH CRC is independent: data_valid=false still permits voice extraction.
// Voice repetition coding cannot detect all errors; voice_present is NOT a CRC.
bool decode(const Frame &frame, Metadata &metadata, Voice &voice);
} // namespace fusion
} // namespace ht
