// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <ht/audio.hpp>
#include <ht/fusion_settings.hpp>
namespace ht {
enum class FusionPhase : uint8_t {
    Idle, Starting, Receiving, Prepared, Transmitting, Finished, Fault
};
struct FusionStatus {
    FusionPhase phase = FusionPhase::Idle;
    int error = 0;
    int codec_error = 0;
    bool codec_encode_available = false;
    bool codec_decode_available = false;
    bool rx_active = false;
    bool rx_audio_timing_muted = false;
    char callsign[11] = {};
    uint8_t dgid = 0;
    uint32_t frames = 0, bad_frames = 0, data_crc_errors = 0, corrected_triplets = 0;
    uint32_t speaker_drops = 0;
    uint32_t encode_max_us = 0, decode_max_us = 0, codec_overruns = 0;
};
// One worker owns codec/framing; controller owns RF and audio sessions.
int fusion_receive(AudioSession session, const FusionSettings &settings);
int fusion_prepare_transmit(AudioSession session, const FusionSettings &settings);
int fusion_begin_transmit();
int fusion_finish_transmit();
void fusion_cancel();
FusionStatus fusion_status();
} // namespace ht
