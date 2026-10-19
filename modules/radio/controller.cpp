// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
#include <ht/backend.hpp>
#ifdef CONFIG_HT_COMPANION
#include <ht/companion.h>
#endif
#include <string.h>
#include <zephyr/kernel.h>

namespace ht {
bool same_operating(const RadioConfig &a, const RadioConfig &b) {
    return a.rx_frequency_hz == b.rx_frequency_hz && a.tx_frequency_hz == b.tx_frequency_hz &&
           a.tx_inhibit == b.tx_inhibit && a.power_mw == b.power_mw && a.mode == b.mode &&
           a.bandwidth == b.bandwidth && a.squelch == b.squelch &&
           (a.mode == Mode::M17
                ? a.m17.destination == b.m17.destination && a.m17.can == b.m17.can &&
                      a.m17.rx_can_check == b.m17.rx_can_check &&
                      !strncmp(a.m17.callsign, b.m17.callsign, sizeof(a.m17.callsign))
                : a.mode == Mode::FusionDn
                    ? a.fusion.tx_dgid == b.fusion.tx_dgid &&
                          a.fusion.rx_dgid_check == b.fusion.rx_dgid_check &&
                          a.fusion.rx_dgid == b.fusion.rx_dgid
                : same_tone(a.rx_tone, b.rx_tone) && same_tone(a.tx_tone, b.tx_tone));
}

int validate_config(const RadioConfig &config) {
    const auto &caps = backend_capabilities();
    const uint32_t frequencies[] = {config.rx_frequency_hz, config.tx_frequency_hz};
    for (uint32_t frequency : frequencies) {
        bool in_band = false;
        for (const auto &band : caps.bands) {
            in_band |= frequency >= band.min_hz && frequency <= band.max_hz;
        }
        if (!in_band) {
            return -EINVAL;
        }
    }
    if (config.power_mw == 0 || config.power_mw > caps.max_power_mw || config.squelch > 15 ||
        config.gain > 15 || config.fm_ctcss_level > 127 ||
        !valid_transmit_limit(config.transmit_limit_s) ||
        (config.mode != Mode::Fm && config.mode != Mode::M17 && config.mode != Mode::FusionDn) ||
        (config.bandwidth != Bandwidth::Narrow && config.bandwidth != Bandwidth::Wide)) {
        return -EINVAL;
    }
    if (!valid_fusion_audio_settings(config.fusion_audio) ||
        (config.mode == Mode::FusionDn && !valid_fusion_channel_settings(config.fusion))) {
        return -EINVAL;
    }
    if (config.mode == Mode::FusionDn && !caps.fusion_dn) {
        return -ENOTSUP;
    }
    if (config.mode == Mode::M17 && !valid_m17_settings(config.m17)) {
        return -EINVAL;
    }
    if ((config.mode == Mode::M17 && !caps.m17) || (config.gain && !caps.gain)) {
        return -ENOTSUP;
    }
    const Tone tones[] = {config.rx_tone, config.tx_tone};
    for (const auto &tone : tones) {
        if (!valid_tone(tone)) {
            return -EINVAL;
        }
        if ((tone.kind == ToneKind::Ctcss && !caps.ctcss) ||
            (tone.kind == ToneKind::Dcs && !caps.dcs)) {
            return -ENOTSUP;
        }
    }
    // An unset local callsign is valid for reception, but never for digital voice TX.
    if (config.callsign[0] && !valid_callsign(config.callsign)) {
        return -EINVAL;
    }
    return 0;
}

int RadioController::fail(int error) {
    modem_disable();
    radio_fusion_stop();
    state_.fusion_enabled = false;
    backend_fusion(false, state_.fusion_settings);
    state_.modem_enabled = packet_tx_ = false;
    chime_active_ = false;
    backend_stop();
    state_.monitor_active = false;
    state_.receive_override = ReceiveOverride::Normal;
    tx_deadline_ms_ = 0;
    state_.tx_remaining_s = 0;
    state_.tx_warning = state_.tx_timed_out = false;
    state_.phase = state_.power_active ? RadioPhase::Fault : RadioPhase::Inactive;
    state_.fault = error < 0 ? error : -EIO;
    state_.rx_active = false;
    state_.rx_registers = {};
    memset(state_.received_callsign, 0, sizeof(state_.received_callsign));
    return state_.fault;
}

void RadioController::report_fault(int error) {
    if (error && !state_.fault) {
        fail(error);
    }
}

int RadioController::receive() {
    state_.monitor_active = false;
    tx_deadline_ms_ = 0;
    state_.tx_remaining_s = 0;
    state_.tx_warning = false;
    const int error = apply_receive_override();
    if (error) {
        return fail(error);
    }
    state_.phase = RadioPhase::Receiving;
    state_.rx_active = false;
    state_.rx_registers = {};
    state_.m17_quality = {};
    memset(state_.received_callsign, 0, sizeof(state_.received_callsign));
    return 0;
}

int RadioController::apply_receive_override() {
    // Only the backend sees the temporary RX frequency. The authoritative
    // configuration (including TX and persisted VFO/channel data) stays intact.
    RadioConfig receive_config = state_.config;
    if (state_.receive_override == ReceiveOverride::ListenTx) {
        receive_config.rx_frequency_hz = receive_config.tx_frequency_hz;
    }
    int error = state_.receive_override == ReceiveOverride::ListenTx
                    ? backend_configure(receive_config, state_.fm_rx_controls)
                    : 0;
    if (!error) {
        error = backend_receive();
    }
    const bool monitor =
        state_.receive_override != ReceiveOverride::Normal && state_.config.mode == Mode::Fm;
    if (!error && monitor) {
        error = backend_monitor(true);
    }
    state_.monitor_active = !error && monitor;
    return error;
}

int RadioController::start(const RadioConfig &config, bool power_active,
                           const Selection &selection) {
    const uint32_t generation = state_.generation + 1;
    const uint32_t shutdown_sequence = state_.shutdown_sequence;
    const int64_t shutdown_ms = state_.shutdown_ms;
    modem_disable();
    radio_fusion_stop();
    backend_fusion(false, {});
    packet_tx_ = false;
    state_ = {};
    state_.shutdown_sequence = shutdown_sequence;
    state_.shutdown_ms = shutdown_ms;
    state_.generation = generation;
    state_.power_active = power_active;
    chime_active_ = false;
    chime_deadline_ = 0;
    ptt_ = false;
    remote_ptt_ = false;
    ptt_armed_ = power_active;
    monitor_pressed_ = false;
    tx_deadline_ms_ = 0;
    backend_stop();
    int error = valid_selection(selection) ? validate_config(config) : -EINVAL;
#ifdef CONFIG_HT_COMPANION
    if (!error) {
        error = ht_companion_restore_console();
    }
#endif
    if (error) {
        return fail(error);
    }
    state_.config = config;
    state_.selection = selection;
    if (!power_active) {
        state_.phase = RadioPhase::Inactive;
        return 0;
    }
    error = backend_init(state_.config);
    if (error) {
        return fail(error);
    }
    if (!radio_power_requested()) {
        set_power(false);
        return 0;
    }
    return configure(config, state_.fm_rx_controls);
}

int RadioController::configure(const RadioConfig &config, const FmRxControls &controls) {
    const int validation = validate_config(config);
    if (validation) {
        return validation;
    }
    chime_active_ = false;
    state_.monitor_active = false;
    backend_stop();
    const int error = backend_configure(config, controls);
    if (error) {
        return fail(error);
    }
    state_.config = config;
    if (!state_.fusion_enabled) {
        state_.fusion_settings = fusion_settings_for(config);
    }
    state_.fm_rx_controls = controls;
    state_.receive_override = ReceiveOverride::Normal;
    const int result = receive();
    if (result == 0) {
        ++state_.configuration_revision;
    }
    return result;
}

int RadioController::execute(const RadioCommand &command) {
    if (command.kind != CommandKind::Fusion && state_.fusion_enabled) {
        stop_fusion();
    }
    // A settings/channel operation discards packet authorization before any retune.
    if (command.kind != CommandKind::Modem && state_.modem_enabled) {
        stop_modem();
    }
    int error = 0;
    if (!state_.power_active) {
        error = -EHOSTDOWN;
    } else if (state_.phase == RadioPhase::Fault) {
        error = state_.fault;
    } else {
        switch (command.kind) {
        case CommandKind::Fusion:
#ifdef CONFIG_HT_FUSION_PROTOCOL
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                !same_selection(command.selection, state_.selection) ||
                command.fusion_epoch != radio_fusion_epoch() ||
                command.fusion_ptt_sequence != radio_ptt_press_sequence()) {
                error = -ESTALE;
            } else if (!valid_fusion_settings(command.fusion_settings)) {
                error = -EINVAL;
            } else if (state_.phase != RadioPhase::Receiving || ptt_ || radio_ptt_requested()) {
                error = -EBUSY;
            } else {
                backend_stop();
                error = backend_fusion(command.fusion_enabled, command.fusion_settings);
                if (!error) {
                    state_.fusion_enabled = command.fusion_enabled;
                    state_.fusion_settings = command.fusion_settings;
                    memset(state_.fusion_settings.callsign, 0,
                           sizeof(state_.fusion_settings.callsign));
                    memcpy(state_.fusion_settings.callsign, state_.config.callsign,
                           sizeof(state_.config.callsign));
                    fusion_epoch_ = command.fusion_epoch;
                    state_.receive_override = ReceiveOverride::Normal;
                    radio_remote_session(0);
                    error = backend_configure(state_.config, state_.fm_rx_controls);
                    if (!error) {
                        error = receive();
                    }
                    if (error) {
                        fail(error);
                    }
                }
            }
#else
            error = -ENOTSUP;
#endif
            break;
        case CommandKind::Modem:
#ifdef CONFIG_HT_MODEM
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                command.modem_epoch != modem_epoch() ||
                (command.modem_entry_token && command.modem_entry_token != modem_entry_ticket()) ||
                command.modem_ptt_sequence != radio_ptt_press_sequence()) {
                error = -ESTALE;
            } else if (state_.phase != RadioPhase::Receiving || radio_ptt_requested()) {
                error = -EBUSY;
            } else if (state_.config.mode != Mode::Fm || !command.modem_settings.level ||
                       command.modem_settings.level > 100) {
                error = -EINVAL;
            } else {
                stop_modem();
                modem_settings(command.modem_settings);
                if (command.modem_enabled) {
                    radio_remote_session(0);
                    modem_enable();
                    if ((command.modem_entry_token &&
                         command.modem_entry_token != modem_entry_ticket()) ||
                        command.modem_ptt_sequence != radio_ptt_press_sequence() ||
                        radio_ptt_requested()) {
                        modem_disable();
                        error = -ECANCELED;
                    }
                    state_.modem_enabled = modem_enabled();
                }
                state_.receive_override = ReceiveOverride::Normal;
                // ListenTx temporarily retunes the backend without changing state_.config.
                // Restore the authoritative channel before opening the modem RX route.
                const int configure_error = backend_configure(state_.config, state_.fm_rx_controls);
                const int route_error = configure_error ? fail(configure_error) : receive();
                error = route_error ? route_error : error;
            }
#else
            error = -ENOTSUP;
#endif
            break;
        case CommandKind::ApplyVfo:
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                !same_selection(command.selection, state_.selection)) {
                error = -ESTALE;
                break;
            }
            if (state_.phase != RadioPhase::Receiving || ptt_ || radio_ptt_requested()) {
                error = -EBUSY;
                break;
            }
            if (state_.selection.operating != Operating::Vfo) {
                error = -EINVAL;
                break;
            }
            error = configure(command.config, state_.fm_rx_controls);
            break;
        case CommandKind::Configure: {
            const bool changed = !same_operating(state_.config, command.config);
            error = state_.phase == RadioPhase::Receiving
                        ? configure(command.config, state_.fm_rx_controls)
                        : -EBUSY;
            if (!error && changed) {
                state_.selection.operating = Operating::Vfo;
            }
            break;
        }
        case CommandKind::Recall:
        case CommandKind::Edit:
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision) {
                error = -ESTALE;
            } else if (!command.id || !valid_selection(command.selection)) {
                error = -EINVAL;
            } else {
                error = state_.phase != RadioPhase::Receiving ? -EBUSY
                        : command.kind == CommandKind::Recall
                            ? configure(command.config, state_.fm_rx_controls)
                            : 0;
                if (!error) {
                    state_.selection = command.selection;
                    if (command.kind == CommandKind::Edit) {
                        ++state_.configuration_revision;
                    }
                }
            }
            break;
        case CommandKind::ReceiveOverride:
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                !same_selection(command.selection, state_.selection)) {
                error = -ESTALE;
            } else if (command.receive_override > ReceiveOverride::ListenTx) {
                error = -EINVAL;
            } else if (state_.phase != RadioPhase::Receiving || ptt_ || radio_ptt_requested()) {
                error = -EBUSY;
            } else if (command.receive_override == ReceiveOverride::Monitor &&
                       (state_.config.mode != Mode::Fm || !backend_capabilities().fm_monitor)) {
                error = -ENOTSUP;
            } else {
                state_.receive_override = command.receive_override;
                error = backend_configure(state_.config, state_.fm_rx_controls);
                error = error ? fail(error) : receive();
            }
            break;
        case CommandKind::QuickControls: {
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                !same_selection(command.selection, state_.selection)) {
                error = -ESTALE;
                break;
            }
            RadioConfig config = state_.config;
            config.gain = command.config.gain;
            config.squelch = command.config.squelch;
            error = config.mode != Mode::Fm && config.squelch != state_.config.squelch ? -ENOTSUP
                    : state_.phase != RadioPhase::Receiving                            ? -EBUSY
                    : config.gain == state_.config.gain && config.squelch == state_.config.squelch
                        ? 0
                        : configure(config, state_.fm_rx_controls);
            break;
        }
        case CommandKind::LnaPolarity:
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                !same_selection(command.selection, state_.selection)) {
                error = -ESTALE;
            } else if (state_.phase != RadioPhase::Receiving || ptt_ || radio_ptt_requested()) {
                error = -EBUSY;
            } else if (!backend_capabilities().registers) {
                error = -ENOTSUP;
            } else if (state_.config.lna_inverted != command.config.lna_inverted) {
                RadioConfig config = state_.config;
                config.lna_inverted = command.config.lna_inverted;
                error = configure(config, state_.fm_rx_controls);
            }
            break;
        case CommandKind::FmCtcssLevel:
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                !same_selection(command.selection, state_.selection)) {
                error = -ESTALE;
            } else if (command.config.fm_ctcss_level > 127) {
                error = -EINVAL;
            } else if (state_.phase != RadioPhase::Receiving || ptt_ || radio_ptt_requested()) {
                error = -EBUSY;
            } else if (state_.config.mode != Mode::Fm) {
                error = -ENOTSUP;
            } else if (state_.config.fm_ctcss_level != command.config.fm_ctcss_level) {
                RadioConfig config = state_.config;
                config.fm_ctcss_level = command.config.fm_ctcss_level;
                error = configure(config, state_.fm_rx_controls);
            }
            break;
        case CommandKind::FusionAudio:
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                !same_selection(command.selection, state_.selection)) {
                error = -ESTALE;
            } else if (!valid_fusion_audio_settings(command.config.fusion_audio)) {
                error = -EINVAL;
            } else if (state_.phase != RadioPhase::Receiving || ptt_ || radio_ptt_requested()) {
                error = -EBUSY;
            } else {
                RadioConfig config = state_.config;
                config.fusion_audio = command.config.fusion_audio;
                error = configure(config, state_.fm_rx_controls);
            }
            break;
        case CommandKind::FmRxControls:
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                !same_selection(command.selection, state_.selection)) {
                error = -ESTALE;
            } else if (!valid_fm_rx_controls(command.fm_rx_controls)) {
                error = -EINVAL;
            } else if (state_.phase != RadioPhase::Receiving || ptt_ || radio_ptt_requested()) {
                error = -EBUSY;
            } else if (state_.config.mode != Mode::Fm || !backend_capabilities().registers) {
                error = -ENOTSUP;
            } else if (state_.fm_rx_controls.weak_filter != command.fm_rx_controls.weak_filter ||
                       state_.fm_rx_controls.af_dac_gain != command.fm_rx_controls.af_dac_gain) {
                error = configure(state_.config, command.fm_rx_controls);
            }
            break;
        case CommandKind::TransmitLimit:
            if (command.expected_generation != state_.generation ||
                command.expected_revision != state_.configuration_revision ||
                !same_selection(command.selection, state_.selection)) {
                error = -ESTALE;
            } else if (!valid_transmit_limit(command.config.transmit_limit_s)) {
                error = -EINVAL;
            } else if (state_.phase != RadioPhase::Receiving || ptt_) {
                error = -EBUSY;
            } else if (state_.config.transmit_limit_s != command.config.transmit_limit_s) {
                state_.config.transmit_limit_s = command.config.transmit_limit_s;
                ++state_.configuration_revision;
            }
            break;
        case CommandKind::EnterDiagnostics:
            if (state_.phase != RadioPhase::Receiving || ptt_) {
                error = -EBUSY;
            } else if (!backend_capabilities().registers) {
                error = -ENOTSUP;
            } else {
                state_.monitor_active = false;
                backend_stop();
                state_.phase = RadioPhase::Diagnostics;
                state_.rx_active = false;
                memset(state_.received_callsign, 0, sizeof(state_.received_callsign));
            }
            break;
        case CommandKind::ExitDiagnostics:
            if (state_.phase != RadioPhase::Diagnostics || ptt_) {
                error = -EBUSY;
            } else {
                error = backend_init(state_.config);
                if (error) {
                    fail(error);
                } else {
                    error = configure(state_.config, state_.fm_rx_controls);
                }
            }
            break;
        case CommandKind::ReadRegister:
        case CommandKind::WriteRegister:
            if (state_.phase != RadioPhase::Diagnostics) {
                error = -EBUSY;
            } else if (command.register_address > 0x7f) {
                error = -EINVAL;
            } else if (command.kind == CommandKind::ReadRegister) {
                error = backend_read_register(command.register_address, state_.register_value);
            } else {
                error = backend_write_register(command.register_address, command.register_value);
            }
            break;
        default:
            error = -EINVAL;
        }
    }
#ifdef CONFIG_HT_MODEM
    if (command.kind == CommandKind::Modem && command.modem_entry_token) {
        if (command.modem_entry_token != modem_entry_ticket()) {
            modem_disable();
            error = -ECANCELED;
        }
        state_.modem_entry_token = command.modem_entry_token;
        state_.modem_entry_error = error;
        return error;
    }
#endif
    if (command.kind == CommandKind::Recall || command.kind == CommandKind::Edit) {
        state_.recall_id = command.id;
        state_.recall_generation = state_.generation;
        state_.recall_error = error;
    } else {
        state_.command_id = command.id;
        state_.command_error = error;
    }
    return error;
}

void RadioController::set_ptt(bool pressed) {
    if (pressed && state_.modem_enabled) {
        stop_modem();
    }
    apply_ptt(pressed, false);
}

void RadioController::set_remote_ptt(bool pressed) {
    apply_ptt(pressed, true);
}

void RadioController::apply_ptt(bool pressed, bool remote) {
    // An on transition disarms TX even if the physical level was already held.
    // A released sample while active is required before a subsequent press.
    if (!pressed && state_.power_active) {
        ptt_armed_ = true;
    }
    if (pressed == ptt_) {
        return;
    }
    ptt_ = pressed;
    if (pressed) {
        remote_ptt_ = remote;
    }
    if (pressed) {
        startup_chime(false);
        if (state_.receive_override == ReceiveOverride::Normal) {
            cancel_monitor();
        }
    }
    state_.ptt_error = 0;
    if (!pressed) {
        state_.tx_timed_out = false;
    }
    if (!pressed && state_.phase == RadioPhase::Transmitting) {
        const auto lease_deadline = remote_ptt_ ? radio_remote_ptt_deadline() : 0;
        const auto deadline =
            lease_deadline && (!tx_deadline_ms_ || lease_deadline < tx_deadline_ms_)
                ? lease_deadline
                : tx_deadline_ms_;
        const int error = backend_finish_transmit(deadline, remote_ptt_);
        if (error == -ETIME && remote_ptt_) {
            backend_stop();
            receive();
            return;
        }
        if (error == -ECANCELED && state_.fusion_enabled &&
            fusion_epoch_ != radio_fusion_epoch()) {
            stop_fusion();
            return;
        }
        if (error == -ECANCELED && !radio_power_requested()) {
            set_power(false);
            return;
        }
        if (error == -ETIME && tx_deadline_ms_ && k_uptime_get() >= tx_deadline_ms_) {
            expire_transmit();
            return;
        }
        if (error) {
            fail(error);
            return;
        }
        backend_stop();
        receive();
    } else if (pressed && state_.phase == RadioPhase::Receiving) {
        if (!ptt_armed_ || (remote && state_.fusion_enabled)) {
            state_.ptt_error = -EPERM;
            return;
        }
        if (state_.config.tx_inhibit) {
            state_.ptt_error = -EPERM;
            return;
        }
        if ((state_.fusion_enabled || state_.config.mode != Mode::Fm) &&
            !valid_callsign(state_.config.callsign)) {
            state_.ptt_error = -EADDRNOTAVAIL;
            return;
        }
        if ((state_.config.mode == Mode::FusionDn || state_.fusion_enabled) &&
            (!state_.fusion_enabled || state_.fusion_settings.source == FusionSource::Microphone) &&
            !backend_status().fusion_status.codec_encode_available) {
            state_.ptt_error = -ENOTSUP;
            return;
        }
        cancel_monitor();
        if (state_.fault) {
            return;
        }
        backend_stop();
        int64_t started_ms = 0;
        int error = state_.receive_override == ReceiveOverride::ListenTx
                        ? backend_configure(state_.config, state_.fm_rx_controls)
                        : 0;
        if (!error) {
            error = backend_transmit(started_ms);
        }
        if (error == -ECANCELED) {
            backend_stop();
            if (!radio_power_requested()) {
                set_power(false);
            } else {
                receive();
            } // Released during preparation; not a hardware fault.
        } else if (error) {
            fail(error);
        } else {
            state_.phase = RadioPhase::Transmitting;
            tx_deadline_ms_ =
                state_.config.transmit_limit_s
                    ? started_ms + static_cast<int64_t>(state_.config.transmit_limit_s) * 1000
                    : 0;
            if (state_.fusion_enabled) {
                const int64_t limit = started_ms + 60000;
                if (!tx_deadline_ms_ || tx_deadline_ms_ > limit) {
                    tx_deadline_ms_ = limit;
                }
            }
            state_.tx_remaining_s = tx_deadline_ms_ ? (tx_deadline_ms_ - started_ms) / 1000 : 0;
            state_.rx_active = false;
            memset(state_.received_callsign, 0, sizeof(state_.received_callsign));
        }
    }
}

void RadioController::set_power(bool active) {
    if (active == state_.power_active) {
        return;
    }
    modem_disable();
    radio_fusion_stop();
    state_.fusion_enabled = false;
    backend_fusion(false, state_.fusion_settings);
    state_.modem_enabled = packet_tx_ = false;
    state_.power_active = active;
    ++state_.generation; // Cancel UI drafts/queued commands even on a coalesced cycle.
    if (!active) {
        ++state_.shutdown_sequence;
    }
    ptt_armed_ = false;
    backend_stop(); // PA/audio stop before any reinitialization or storage work.
    if (!active) {
        state_.shutdown_ms = k_uptime_get();
    }
    state_.monitor_active = false;
    state_.receive_override = ReceiveOverride::Normal;
    monitor_pressed_ = true; // Auxiliary hold also needs a fresh release/repress.
    tx_deadline_ms_ = 0;
    state_.tx_remaining_s = 0;
    state_.tx_warning = state_.tx_timed_out = false;
    state_.rx_active = false;
    memset(state_.received_callsign, 0, sizeof(state_.received_callsign));
    if (!active) {
        state_.phase = RadioPhase::Inactive;
        return;
    }
    if (state_.fault) {
        fail(state_.fault);
        return;
    }
    const int error = backend_init(state_.config);
    if (error) {
        fail(error);
    } else if (!radio_power_requested()) {
        set_power(false);
    } else {
        configure(state_.config, state_.fm_rx_controls);
    }
}

void RadioController::cancel_monitor() {
    if (!state_.monitor_active) {
        return;
    }
    state_.monitor_active = false;
    const int error = backend_monitor(false);
    if (error) {
        fail(error);
    } else {
        poll();
    } // Restore normal RSSI/tone gating immediately.
}

void RadioController::set_monitor(bool pressed) {
    if (pressed == monitor_pressed_) {
        return;
    }
    monitor_pressed_ = pressed; // Consume held level even when activation is excluded.
    if (!pressed) {
        cancel_monitor();
    } else if (!state_.fusion_enabled && !ptt_ && state_.phase == RadioPhase::Receiving && state_.config.mode == Mode::Fm &&
               backend_capabilities().fm_monitor) {
        const int error = backend_monitor(true);
        if (error) {
            fail(error);
        } else {
            state_.monitor_active = true;
            poll();
        }
    }
}

void RadioController::interrupt_monitor(bool held) {
    monitor_pressed_ = held;
    if (state_.receive_override == ReceiveOverride::Normal) {
        cancel_monitor();
    }
}

void RadioController::expire_transmit() {
    if (packet_tx_) {
        modem_disable();
        state_.modem_enabled = packet_tx_ = false;
    }
    // Forced stop bypasses queued protocol termination, just as fault shutdown
    // does. Keep the sampled PTT level held so only release/repress can rekey.
    backend_stop();
    if (!receive()) {
        state_.tx_timed_out = ptt_;
        state_.ptt_error = ptt_ ? -ETIMEDOUT : 0;
    }
}

void RadioController::startup_chime(bool enabled) {
    enabled = enabled && !state_.fusion_enabled && !state_.modem_enabled && state_.power_active && !state_.fault && !ptt_ &&
              state_.phase == RadioPhase::Receiving;
    if (chime_active_ && (!enabled || k_uptime_get() >= chime_deadline_)) {
        chime_active_ = false;
        backend_stop();
        if (state_.power_active && !state_.fault && state_.phase == RadioPhase::Receiving) {
            receive();
        }
    } else if (enabled && !chime_active_ && !chime_deadline_) {
        chime_deadline_ = k_uptime_get() + 1000;
        const int error = backend_startup_chime();
        if (error) {
            fail(error);
        } else {
            chime_active_ = true;
        }
    }
}

void RadioController::stop_modem() {
    modem_disable();
    if (state_.modem_enabled) {
        state_.modem_enabled = packet_tx_ = false;
        backend_stop();
        if (state_.power_active && !state_.fault) {
            receive();
        }
    }
}

void RadioController::stop_fusion() {
    radio_fusion_stop();
    if (!state_.fusion_enabled) {
        return;
    }
    state_.fusion_enabled = false;
    state_.fusion_settings = fusion_settings_for(state_.config);
    ptt_armed_ = false;
    backend_stop();
    int error = backend_fusion(false, state_.fusion_settings);
    if (!error && state_.power_active && !state_.fault) {
        error = backend_configure(state_.config, state_.fm_rx_controls);
        if (!error) {
            error = receive();
        }
    }
    if (error) {
        fail(error);
    }
}

void RadioController::poll() {
    if (state_.fusion_enabled && fusion_epoch_ != radio_fusion_epoch()) {
        stop_fusion();
    }
#ifdef CONFIG_HT_MODEM
    if (state_.modem_enabled && !modem_enabled()) {
        stop_modem();
    }
    if (state_.modem_enabled) {
        const auto modem = modem_status();
        if (modem.error) {
            fail(modem.error);
            return;
        }
        if (packet_tx_ && modem.finished) {
            modem_complete();
            packet_tx_ = false;
            backend_stop();
            receive();
        }
    }
#endif
    if (state_.phase == RadioPhase::Fault || state_.phase == RadioPhase::Inactive) {
        return;
    }
    // Lease expiry is sampled by the controller, independent of a browser release event.
    if (state_.phase == RadioPhase::Transmitting && remote_ptt_ && !radio_remote_ptt_requested()) {
        set_remote_ptt(false);
        if (state_.phase != RadioPhase::Receiving) {
            return;
        }
    }
    const auto status = backend_status();
    if (status.error) {
        fail(status.error);
        return;
    }
    if (state_.fusion_enabled || state_.config.mode == Mode::FusionDn) {
        state_.fusion_status = status.fusion_status;
        if (state_.phase == RadioPhase::Transmitting &&
            status.fusion_status.phase == FusionPhase::Finished) {
            backend_stop();
            ptt_armed_ = false;
            receive();
            return;
        }
    }
    if (state_.phase == RadioPhase::Transmitting && tx_deadline_ms_) {
        const int64_t remaining_ms = tx_deadline_ms_ - k_uptime_get();
        if (remaining_ms <= 0) {
            expire_transmit();
            return;
        }
        state_.tx_remaining_s = (remaining_ms + 999) / 1000;
        state_.tx_warning = remaining_ms <= 10000;
    }
#ifdef CONFIG_HT_MODEM
    if (state_.modem_enabled && state_.phase == RadioPhase::Receiving &&
        !state_.config.tx_inhibit && !radio_ptt_requested() && modem_admit(status.rx_active)) {
        backend_stop();
        int64_t started_ms = 0;
        const int error = backend_transmit(started_ms);
        if (error == -ECANCELED) {
            stop_modem();
        } else if (error) {
            fail(error);
        } else {
            packet_tx_ = true;
            remote_ptt_ = false;
            state_.phase = RadioPhase::Transmitting;
            // Maximum 330-byte stuffed packet plus both 2.55 s timing fields is <9 s.
            // This independent cap also bounds a wedged worker when voice limit is off.
            tx_deadline_ms_ = started_ms + 10000;
            if (state_.config.transmit_limit_s &&
                state_.config.transmit_limit_s * 1000 < 10000) {
                tx_deadline_ms_ = started_ms + state_.config.transmit_limit_s * 1000;
            }
        }
    }
#endif
    state_.rssi_dbm = status.rssi_dbm;
    state_.rx_registers = status.rx_registers;
    state_.rx_active = state_.phase == RadioPhase::Receiving && status.rx_active;
    state_.m17_quality = state_.phase == RadioPhase::Receiving && state_.config.mode == Mode::M17
                             ? status.m17_quality
                             : m17::ReceiveStatistics{};
    memset(state_.received_callsign, 0, sizeof(state_.received_callsign));
    if (state_.rx_active && state_.config.mode == Mode::M17 && valid_callsign(status.callsign)) {
        memcpy(state_.received_callsign, status.callsign, sizeof(status.callsign));
    }
}
} // namespace ht
