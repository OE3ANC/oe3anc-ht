// SPDX-License-Identifier: GPL-3.0-or-later
#include <ht/fusion.hpp>
#include "ambe.h"
#include <ht/fusion_codec.hpp>
#include <ht/fusion_modem.hpp>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
using namespace ht::fusion;

static Voice patterned_voice() {
    Voice v;
    for (unsigned b = 0; b < 5; ++b) {
        for (unsigned i = 0; i < 49; ++i) {
            v.bits[b][i] = ((i * 13 + b * 7) % 17) < 8;
        }
    }
    return v;
}

static std::vector<Frame> fixtures(const char *path) {
    std::ifstream input(path);
    std::vector<Frame> frames;
    std::string line;
    while (std::getline(input, line)) {
        assert(line.size() == 240);
        Frame frame;
        for (unsigned i = 0; i < 120; ++i) {
            frame.bytes[i] = std::stoul(line.substr(i * 2, 2), nullptr, 16);
        }
        frames.push_back(frame);
    }
    assert(frames.size() == 9);
    return frames;
}

static void framing(const std::vector<Frame> &refs) {
    Voice v = patterned_voice();
    unsigned fixture = 0;
    for (unsigned kind = 0; kind < 3; ++kind) {
        for (unsigned fn = 0; fn < (kind == 1 ? 7 : 1); ++fn) {
            Frame actual;
            assert(encode(static_cast<Kind>(kind), "N0CALL", "ALL", 42, fn, v, actual));
            if (memcmp(actual.bytes, refs[fixture].bytes, 120)) {
                for (unsigned i = 0; i < 120; ++i) {
                    if (actual.bytes[i] != refs[fixture].bytes[i]) {
                        fprintf(stderr, "fixture%u byte%u actual%02x expected%02x\n", fixture, i,
                                actual.bytes[i], refs[fixture].bytes[i]);
                    }
                }
                assert(false);
            }
            Metadata m;
            Voice decoded;
            assert(decode(refs[fixture++], m, decoded));
            assert(m.kind == static_cast<Kind>(kind) && m.number == fn && m.total == 6 &&
                   m.dgid == 42);
            assert(m.data_valid && m.corrected_triplets == 0);
            if (kind != 1 || fn == 1) {
                assert(m.source_valid && !strcmp(m.source, "N0CALL"));
            }
            if (kind != 1 || fn == 0) {
                assert(m.destination_valid && !strcmp(m.destination, "ALL"));
            }
            if (kind == 1) {
                assert(m.voice_present && !memcmp(v.bits, decoded.bits, sizeof(v.bits)));
            }
        }
    }
    Frame changed = refs[2];
    Metadata m;
    Voice decoded;
    // FICH convolution and Golay correct a single transmitted bit.
    changed.bytes[9] ^= 0x20;
    assert(decode(changed, m, decoded) && m.source_valid);
    changed = refs[2];
    // First triplet bit, interleaved at offset0, one correction without data loss.
    changed.bytes[35] ^= 0x80;
    assert(decode(changed, m, decoded) && m.corrected_triplets == 1);
    assert(!memcmp(v.bits, decoded.bits, sizeof(v.bits)));
    changed = refs[2];
    for (unsigned b = 0; b < 5; ++b) {
        memset(changed.bytes + 30 + 18 * b, 0, 5);
    }
    assert(decode(changed, m, decoded) && !m.data_valid && !m.source_valid && m.voice_present);
    assert(!memcmp(v.bits, decoded.bits, sizeof(v.bits)));
    memset(changed.bytes + 5, 0, 25);
    assert(!decode(changed, m, decoded));
    changed = refs[0];
    changed.bytes[0] ^= 1;
    assert(!decode(changed, m, decoded));
    changed = refs[0];
    assert(!encode(Kind::Header, "CALLSIGNTOOLONG", "ALL", 0, 0, v, changed));
    assert(!encode(Kind::Header, "", "ALL", 0, 0, v, changed));
    assert(!encode(Kind::Header, "N0CALL", "ALL", 100, 0, v, changed));
    assert(!encode(Kind::Communication, "N0CALL", "ALL", 0, 7, v, changed));
    v.bits[0][0] = 2;
    assert(!encode(Kind::Communication, "N0CALL", "ALL", 0, 0, v, changed));
    assert(!memcmp(changed.bytes, refs[0].bytes, 120));
    puts("PASS independent upstream9 frames, FICH/FEC/CRC, voice triplets, invalid input");
}

static void modem(const std::vector<Frame> &refs) {
    Modulator mod;
    std::vector<int16_t> wave;
    int16_t block[tx_samples];
    Frame preamble;
    memset(preamble.bytes, 0x77, 120);
    mod.render(preamble, block);
    wave.insert(wave.end(), block, block + tx_samples);
    for (const auto &frame : refs) {
        mod.render(frame, block);
        wave.insert(wave.end(), block, block + tx_samples);
    }
    mod.render(preamble, block);
    wave.insert(wave.end(), block, block + tx_samples);
    unsigned cases = 0;
    for (double ppm : {-300.0, 0.0, 300.0}) {
        for (unsigned phase = 0; phase < 5; ++phase) {
            for (bool invert : {false, true}) {
                Demodulator demod;
                Frame got;
                unsigned received = 0;
                // Cross multiple idle timestamp rebases before acquisition.
                for (unsigned i = 0; i < 25000; ++i) {
                    assert(!demod.sample(1800, got));
                }
                uint32_t rng = 12345;
                for (double position = phase * 0.4; position + 1 < wave.size();
                     position += 2 * (1 + ppm * 1e-6)) {
                    const unsigned n = position;
                    const double fraction = position - n;
                    const double value = wave[n] * (1 - fraction) + wave[n + 1] * fraction;
                    rng = rng * 1664525u + 1013904223u;
                    const double noise = int(rng >> 24) - 128;
                    const int16_t sample = value * (invert ? -0.55 : 0.55) + 1800 + noise;
                    if (demod.sample(sample, got)) {
                        assert(received < refs.size());
                        Metadata actual, expected;
                        Voice actual_voice, expected_voice;
                        assert(decode(refs[received], expected, expected_voice));
                        if (!decode(got, actual, actual_voice) || actual.kind != expected.kind ||
                            actual.number != expected.number || actual.dgid != expected.dgid ||
                            !actual.data_valid || strcmp(actual.source, expected.source) ||
                            strcmp(actual.destination, expected.destination) ||
                            memcmp(actual_voice.bits, expected_voice.bits,
                                   sizeof(actual_voice.bits))) {
                            fprintf(stderr, "modem mismatch ppm%g phase%u inv%d frame%u\n", ppm,
                                    phase, invert, received);
                            assert(false);
                        }
                        ++received;
                    }
                }
                assert(received == refs.size());
                ++cases;
            }
        }
    }
    Demodulator silence;
    Frame got;
    for (unsigned i = 0; i < 24000; ++i) {
        assert(!silence.sample(2500, got));
    }
    printf("PASS modem%u cases: phase, +/-300ppm, polarity, DC, gain, noise; no DC false sync\n",
           cases);
}

static void codec() {
    Codec codec;
    int16_t pcm[160] = {}, out[160];
    uint8_t bits[49];
    assert(!codec.encode(pcm, bits));
    assert(codec.init());
    double encode_us = 0, decode_us = 0, max_encode = 0, max_decode = 0;
    int64_t energy = 0;
    for (unsigned frame = 0; frame < 50; ++frame) {
        for (unsigned i = 0; i < 160; ++i) {
            const double t = (frame * 160 + i) / 8000.0;
            pcm[i] = 6000 * sin(2 * 3.141592653589793 * 440 * t);
        }
        auto a = std::chrono::steady_clock::now();
        assert(codec.encode(pcm, bits));
        auto b = std::chrono::steady_clock::now();
        assert(codec.decode(bits, out));
        auto c = std::chrono::steady_clock::now();
        const double enc = std::chrono::duration<double, std::micro>(b - a).count();
        const double dec = std::chrono::duration<double, std::micro>(c - b).count();
        encode_us += enc;
        decode_us += dec;
        max_encode = std::max(max_encode, enc);
        max_decode = std::max(max_decode, dec);
        for (auto sample : out) {
            energy += int64_t(sample) * sample;
        }
    }
    assert(energy > 100000);
    codec.reset();
    memset(pcm, 0, sizeof(pcm));
    assert(codec.encode(pcm, bits) && codec.decode(bits, out));
    bits[1] = 2;
    assert(!codec.decode(bits, out));
    printf(
        "PASS codec50 tone blocks+silence; native us mean/max encode %.1f/%.1f decode %.1f/%.1f\n",
        encode_us / 50, max_encode, decode_us / 50, max_decode);
    printf(
        "RAM objects modemTX=%zu modemRX=%zu codecWrapper=%zu (codec states heap, target timing pending)\n",
        sizeof(Modulator), sizeof(Demodulator), sizeof(Codec));
}

static void codec_predictor() {
    // Independent mbelib gain levels (DroidStar mbe/vocoder_tables.h, AmbeDg).
    // Reconstruct gain directly from raw49, without baocoder's decoder, so
    // matching encoder/decoder mistakes cannot hide runaway differential gain.
    static constexpr double delta_gain[32] = {
        -2.0, -0.67, 0.297941, 0.663728, 1.036829, 1.438136, 1.890077, 2.227970,
        2.478289, 2.667544, 2.793619, 2.893261, 3.020630, 3.138586, 3.237579, 3.322570,
        3.432367, 3.571863, 3.696650, 3.814917, 3.920932, 4.022503, 4.123569, 4.228291,
        4.370569, 4.543700, 4.707695, 4.848879, 5.056757, 5.326468, 5.777581, 6.874496,
    };
    Codec codec;
    assert(codec.init());
    double gamma = 0;
    unsigned clipped = 0;
    int64_t energy = 0;
    for (unsigned frame = 0; frame < 200; ++frame) {
        int16_t pcm[160] = {}, out[160];
        uint8_t bits[49];
        const bool silence = frame >= 80 && frame < 130;
        if (!silence) {
            for (unsigned i = 0; i < 160; ++i) {
                double value = 0;
                const double t = (frame * 160 + i) / 8000.0;
                for (unsigned h = 1; h <= 8; ++h) {
                    value += sin(2 * 3.141592653589793 * 200 * h * t) / h;
                }
                pcm[i] = std::lround(1000 * value);
            }
        }
        assert(codec.encode(pcm, bits) && codec.decode(bits, out));
        const unsigned b2 = bits[8] * 16 + bits[9] * 8 + bits[10] * 4 + bits[11] * 2 +
                            bits[36];
        gamma = delta_gain[b2] + gamma * 0.5;
        // Independent full mbelib synthesis gives steady gamma 6.72..6.83,
        // 201Hz voiced output, and no clipping for this signal.
        if ((frame >= 50 && frame < 80) || frame >= 150) {
            assert(gamma > 6.5 && gamma < 7.0);
            for (auto sample : out) {
                clipped += std::abs(int(sample)) >= 32760;
                energy += int64_t(sample) * sample;
            }
        }
        if (frame == 129) {
            assert(gamma < -3.99);
        }
        if (frame == 130) {
            // Silence must advance the encoder's receiver model too; stale
            // voice history sends too little gain when speech resumes.
            assert(gamma > 4.8 && gamma < 5.0);
        }
    }
    assert(clipped == 0 && energy > 1000000);
    puts("PASS independent raw49 gain predictor: voiced level, silence, voice resumption");
}

static void codec_synthesis_equivalence() {
    uint32_t hash = 2166136261u;
    for (int quality = 1; quality <= 64; ++quality) {
        ambe_parms cur, prev, enhanced;
        ambe_init_parms(&cur, &prev, &enhanced);
        uint32_t rng = 1;
        for (int frame = 0; frame < 8; ++frame) {
            ambe_pitch_from_b0(frame * 15, 7, &cur.f0, &cur.L);
            cur.Ml_exp = 24;
            for (int harmonic = 1; harmonic <= cur.L; ++harmonic) {
                cur.Vl[harmonic] = (harmonic + frame) % 3 == 0;
                cur.Ml[harmonic] = 100000 + harmonic * 1000;
            }
            int16_t pcm[160];
            ambe_synthesize(pcm, &cur, &prev, quality, &rng);
            for (int i = 0; i < 160; ++i) {
                hash = (hash ^ (uint16_t)pcm[i]) * 16777619u;
            }
            hash = (hash ^ rng) * 16777619u;
            for (int i = 1; i <= AMBE_MAX_HARMONICS; ++i) {
                hash = (hash ^ cur.PHIl[i]) * 16777619u;
                hash = (hash ^ cur.PSIl[i]) * 16777619u;
            }
            ambe_move_parms(&cur, &prev);
        }
    }
    // Captured from the original division-based synthesis at 8c9b1c1.
    // Covers all supported qualities, pitch/harmonic changes, both unvoiced
    // transitions, wrapping phases, PCM output and deterministic RNG state.
    assert(hash == 0x19f83666u);
    puts("PASS bit-exact synthesis regression across qualities 1..64");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const auto refs = fixtures(argv[1]);
    framing(refs);
    modem(refs);
    codec();
    codec_predictor();
    codec_synthesis_equivalence();
}
