// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <ht/radio.hpp>

namespace ht {
struct FrequencyBand {
    uint32_t min_hz;
    uint32_t max_hz;
};

struct RadioCapabilities {
    FrequencyBand bands[2];
    uint32_t max_power_mw;
    bool m17;
    bool ctcss;
    bool gain;
    bool registers;
    bool fm_monitor;
    bool dcs; // Both polarities, independent RX/TX.
    bool fusion_dn = false;
};

// Used by channel/VFO editors to skip modes absent on a target.
inline Mode next_mode(Mode mode, int direction, const RadioCapabilities &caps) {
    unsigned next = static_cast<unsigned>(mode);
    do {
        next = (next + 3 + direction) % 3;
    } while ((next == static_cast<unsigned>(Mode::M17) && !caps.m17) ||
             (next == static_cast<unsigned>(Mode::FusionDn) && !caps.fusion_dn));
    return static_cast<Mode>(next);
}

struct BackendStatus {
    bool rx_active = false;
    int16_t rssi_dbm = -127;
    char callsign[10] = {};
    m17::ReceiveStatistics m17_quality;
    Bk4819RxStatus rx_registers;
    FusionStatus fusion_status;
    int error = 0;
};

// Implemented by exactly one compile-time backend. Only the radio service
// calls these functions; observations from other contexts are synchronized
// inside the backend. No backend may retain borrowed configuration pointers.
const RadioCapabilities &backend_capabilities();
int backend_init(const RadioConfig &config);
int backend_configure(const RadioConfig &config, const FmRxControls &controls);
int backend_receive();
int backend_fusion(bool enabled, const FusionSettings &settings);
int backend_startup_chime(); // Speaker only; backend_stop cancels immediately.
// Transient FM RX gating only. stop/configure must discard this override.
int backend_monitor(bool enabled);
// On success return the uptime timestamp of RF keying, after preparation.
int backend_transmit(int64_t &started_ms);
// Normal release only: complete queued protocol termination while RF is keyed.
// Must be bounded and observe pending faults without the service state mutex.
// Fault shutdown bypasses this operation and calls stop immediately.
// A nonzero uptime deadline limits normal drain. Remote drains also observe RF lease
// cancellation. Return -ETIME without latching a peripheral error; caller stops and returns RX.
int backend_finish_transmit(int64_t deadline_ms, bool remote);
void backend_stop(); // Idempotent: unkey before cancelling any audio work.
BackendStatus backend_status();
int backend_read_register(uint8_t address, uint16_t &value);
int backend_write_register(uint8_t address, uint16_t value);
} // namespace ht
