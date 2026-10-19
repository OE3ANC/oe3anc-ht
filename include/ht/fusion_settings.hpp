// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stdint.h>
namespace ht {
enum class FusionSource : uint8_t { Microphone, Tone };
struct FusionChannelSettings {
    uint8_t tx_dgid = 0;
    bool rx_dgid_check = false;
    uint8_t rx_dgid = 0;
};
struct FusionAudioSettings {
    uint8_t level = 50;
    uint8_t mic_gain = 25;
};
inline bool valid_fusion_channel_settings(const FusionChannelSettings &s) {
    return s.tx_dgid <= 99 && s.rx_dgid <= 99;
}
inline bool valid_fusion_audio_settings(const FusionAudioSettings &s) {
    return s.level && s.level <= 100 && s.mic_gain && s.mic_gain <= 100;
}
struct FusionSettings {
    char callsign[11] = "N0CALL";
    uint8_t tx_dgid = 0;
    bool rx_dgid_check = false;
    uint8_t rx_dgid = 0;
    FusionSource source = FusionSource::Microphone;
    bool rx_audio = true;
    uint8_t level = 50;
    uint8_t mic_gain = 25;
    bool invert = true;
};
inline bool valid_fusion_settings(const FusionSettings &s) {
    unsigned n = 0;
    while (n < sizeof(s.callsign) && s.callsign[n]) {
        if (s.callsign[n] < 33 || s.callsign[n] > 126) {
            return false;
        }
        ++n;
    }
    return n < sizeof(s.callsign) && s.tx_dgid <= 99 && s.rx_dgid <= 99 &&
           s.source <= FusionSource::Tone && s.level && s.level <= 100 &&
           s.mic_gain && s.mic_gain <= 100;
}
} // namespace ht
