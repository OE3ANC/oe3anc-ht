// SPDX-License-Identifier: GPL-3.0-or-later
#include "menu.hpp"
#include <ht/backend.hpp>
#include <ht/ui.hpp>
#include <stdio.h>
#include <string.h>
#include <zephyr/sys/util.h>

namespace ht {
static const MenuItem main_menu[] = {EditChannelItem, ChannelsItem,  BanksItem,  RadioItem,
                                     AppearanceItem,  BacklightItem, StatusItem, DevelopmentItem,
                                     ModemItem};
static const MenuItem radio_menu[] = {OperatingItem, VfoStepItem, CallsignItem, TransmitLimitItem,
                                       DnMicGainItem, DnDeviationItem};
static const MenuItem development_menu[] = {DiagnosticsItem,  FmWeakFilterItem, FmAfDacGainItem,
                                            FmCtcssLevelItem, LnaPolarityItem,  CodecStatsItem,
                                            RxPathItem,       RxGainItem,       RxSquelchItem,
                                            FusionItem};

static const MenuItem modem_menu[] = {ModemEnabledItem, ModemStatusItem, ModemDelayItem,
                                      ModemPersistenceItem, ModemSlotItem, ModemTailItem,
                                      ModemDuplexItem, ModemLevelItem, ModemCountersItem,
                                      ModemTxCountItem, ModemDropsItem, ModemQueueItem};

static const MenuItem fusion_menu[] = {
    FusionEnabledItem, FusionSourceItem, FusionCallsignItem, FusionTxDgidItem,
    FusionRxFilterItem, FusionRxDgidItem, FusionRxAudioItem, FusionLevelItem, FusionMicGainItem,
    FusionPolarityItem, FusionStatusItem, FusionPeerItem, FusionFramesItem,
    FusionErrorsItem, FusionTripletsItem, FusionCodecItem, FusionEncodeItem,
    FusionDecodeItem, FusionSpeakerDropsItem, FusionOverrunsItem};

unsigned menu_count(unsigned group) {
#ifndef CONFIG_HT_CODEPLUG_STORAGE
    return RadioItem;
#endif
    return group == 4   ? ARRAY_SIZE(fusion_menu)
           : group == 3   ? ARRAY_SIZE(modem_menu)
           : group == 1   ? ARRAY_SIZE(radio_menu)
           : group == 2 ? ARRAY_SIZE(development_menu)
                        : ARRAY_SIZE(main_menu);
}

unsigned menu_item_at(unsigned position, unsigned group) {
#ifndef CONFIG_HT_CODEPLUG_STORAGE
    return position;
#endif
    return group == 4   ? fusion_menu[position]
           : group == 3   ? modem_menu[position]
           : group == 1   ? radio_menu[position]
           : group == 2 ? development_menu[position]
                        : main_menu[position];
}

unsigned menu_move(unsigned current, Mode mode, int direction, unsigned group) {
    const unsigned count = menu_count(group);
    unsigned index = 0;
    while (index + 1 < count && menu_item_at(index, group) != current) {
        ++index;
    }
    for (unsigned attempt = 0; attempt < count; ++attempt) {
        index = (index + count + direction) % count;
        if (menu_available(menu_item_at(index, group), mode)) {
            return menu_item_at(index, group);
        }
    }
    return current;
}

bool menu_available(unsigned item, Mode mode) {
    if (item >= FusionItem && item <= FusionOverrunsItem) {
#ifdef CONFIG_HT_FUSION_PROTOCOL
        return true;
#else
        return false;
#endif
    }
    if (item >= ModemItem && item <= ModemQueueItem) {
#ifdef CONFIG_HT_MODEM
        return mode == Mode::Fm;
#else
        return false;
#endif
    }
    if (item == CodecStatsItem) {
#ifdef CONFIG_HT_CODEC2
        return true;
#else
        return false;
#endif
    }
    if (item == LnaPolarityItem || item == RxPathItem || item == RxGainItem ||
        item == RxSquelchItem) {
        return backend_capabilities().registers;
    }
    if (item == FmCtcssLevelItem) {
        return mode == Mode::Fm && backend_capabilities().ctcss;
    }
    if (item == FmWeakFilterItem || item == FmAfDacGainItem) {
        return mode == Mode::Fm && backend_capabilities().registers;
    }
#ifndef CONFIG_HT_CODEPLUG_STORAGE
    if (item >= AppearanceItem && item != StatusItem) {
        return false;
    }
#endif
    const auto &caps = backend_capabilities();
    if (item == DnMicGainItem || item == DnDeviationItem) {
        return caps.fusion_dn;
    }
    if (item == BacklightItem && !ui_backend_has_backlight()) {
        return false;
    }
    if (item == QuickControlsItem && !caps.gain && mode != Mode::Fm) {
        return false;
    }
    if (mode != Mode::Fm && (item == BandwidthItem || item == SquelchItem || item == RxToneItem ||
                              item == TxToneItem)) {
        return false;
    }
    return !((item == RxToneItem || item == TxToneItem) && !caps.ctcss) &&
           !(item == GainItem && !caps.gain) && !(item == DiagnosticsItem && !caps.registers);
}

bool menu_inline(unsigned item) {
    return (item >= FusionTxDgidItem && item <= FusionPolarityItem) ||
           item == FusionSourceItem || (item >= ModemDelayItem && item <= ModemLevelItem) ||
           item == LnaPolarityItem || item == DnMicGainItem || item == DnDeviationItem ||
           item == FmCtcssLevelItem || item == FmWeakFilterItem ||
           item == FmAfDacGainItem || item == ModeItem || item == BandwidthItem ||
           item == PowerItem || item == RxToneItem || item == TxToneItem
#ifndef CONFIG_HT_CODEPLUG_STORAGE
           || item == SquelchItem || item == GainItem
#endif
        ;
}

void menu_label(unsigned item, const RadioState &state, uint32_t step, char (&value)[28]) {
    const auto &config = state.config;
    switch (item) {
    case DnMicGainItem:
        snprintf(value, sizeof(value), "DN mic gain: %u%%", state.config.fusion_audio.mic_gain);
        break;
    case DnDeviationItem:
        snprintf(value, sizeof(value), "DN deviation: %u%%", state.config.fusion_audio.level);
        break;
    case FusionItem:
        strcpy(value, "Fusion DN test");
        break;
    case FusionEnabledItem:
        snprintf(value, sizeof(value), "Test override: %s", state.fusion_enabled ? "on" : "off");
        break;
    case FusionSourceItem:
        snprintf(value, sizeof(value), "TX source: %s",
                 state.fusion_settings.source == FusionSource::Tone ? "Tone" : "Mic");
        break;
    case FusionCallsignItem:
        snprintf(value, sizeof(value), "Callsign: %.10s", state.config.callsign);
        break;
    case FusionTxDgidItem:
        snprintf(value, sizeof(value), "TX DG-ID: %02u", state.fusion_settings.tx_dgid);
        break;
    case FusionRxFilterItem:
        snprintf(value, sizeof(value), "RX filter: %s",
                 state.fusion_settings.rx_dgid_check ? "DG-ID" : "All");
        break;
    case FusionRxDgidItem:
        snprintf(value, sizeof(value), "RX DG-ID: %02u", state.fusion_settings.rx_dgid);
        break;
    case FusionRxAudioItem:
        snprintf(value, sizeof(value), "RX audio: %s",
                 state.fusion_enabled && !state.fusion_settings.rx_audio ? "off"
                 : state.fusion_status.rx_audio_timing_muted ? "timing mute"
                 : (state.fusion_enabled || state.config.mode == Mode::FusionDn) &&
                       !state.fusion_status.codec_decode_available ? "no codec"
                 : "on");
        break;
    case FusionLevelItem:
        snprintf(value, sizeof(value), "TX deviation: %u%%", state.fusion_settings.level);
        break;
    case FusionMicGainItem:
        snprintf(value, sizeof(value), "Mic gain: %u%%", state.fusion_settings.mic_gain);
        break;
    case FusionPolarityItem:
        snprintf(value, sizeof(value), "TX polarity: %s",
                 state.fusion_settings.invert ? "invert" : "normal");
        break;
    case FusionStatusItem:
        if (state.fusion_status.error) {
            snprintf(value, sizeof(value), "Transport error: %d", state.fusion_status.error);
            break;
        }
        snprintf(value, sizeof(value), "Status: %s",
                 !state.fusion_enabled && config.mode != Mode::FusionDn ? "Off"
                 : state.fusion_status.error ? "Error"
                 : state.phase == RadioPhase::Transmitting ? "TX"
                 : state.fusion_status.rx_active ? "RX frame" : "Searching");
        break;
    case FusionPeerItem:
        snprintf(value, sizeof(value), "RX: %.10s / %02u",
                 state.fusion_status.callsign[0] ? state.fusion_status.callsign : "--",
                 state.fusion_status.dgid);
        break;
    case FusionFramesItem:
        snprintf(value, sizeof(value), "Frames: %u", state.fusion_status.frames);
        break;
    case FusionErrorsItem:
        snprintf(value, sizeof(value), "Bad %u / CRC %u",
                 MIN(state.fusion_status.bad_frames, 999999u),
                 MIN(state.fusion_status.data_crc_errors, 999999u));
        break;
    case FusionTripletsItem:
        snprintf(value, sizeof(value), "Fixed triples: %u", state.fusion_status.corrected_triplets);
        break;
    case FusionCodecItem:
        if ((state.fusion_enabled || state.config.mode == Mode::FusionDn) &&
            !state.fusion_status.codec_encode_available &&
            !state.fusion_status.codec_decode_available) {
            strcpy(value, "Codec: unavailable");
            break;
        }
        snprintf(value, sizeof(value), "Codec error: %d", state.fusion_status.codec_error);
        break;
    case FusionEncodeItem:
        snprintf(value, sizeof(value), "Encode max: %u us", state.fusion_status.encode_max_us);
        break;
    case FusionDecodeItem:
        snprintf(value, sizeof(value), "Decode max: %u us", state.fusion_status.decode_max_us);
        break;
    case FusionSpeakerDropsItem:
        snprintf(value, sizeof(value), "Speaker drops: %u", state.fusion_status.speaker_drops);
        break;
    case FusionOverrunsItem:
        snprintf(value, sizeof(value), "Codec overruns: %u", state.fusion_status.codec_overruns);
        break;
    case ModemItem:
        strcpy(value, "Modem / KISS");
        break;
#ifdef CONFIG_HT_MODEM
    case ModemEnabledItem:
        snprintf(value, sizeof(value), "AFSK1200: %s", modem_enabled() ? "on" : "off");
        break;
    case ModemStatusItem: {
        const auto stats = modem_status();
        // Present existing controller/carrier and queue state; never change admission here.
        const char *label = !state.modem_enabled || !stats.enabled ? "Off"
                            : stats.transmitting ? "Transmitting"
                            : config.tx_inhibit ? "TX inhibited"
                            : !stats.queued ? "Ready"
                            : state.rx_active && !stats.settings.full_duplex
                                ? "Waiting: channel busy"
                                : "Queued: waiting slot";
        snprintf(value, sizeof(value), "%s", label);
        break;
    }
    case ModemCountersItem:
    case ModemTxCountItem:
    case ModemDropsItem:
    case ModemQueueItem: {
        const auto stats = modem_status();
        const char *label = item == ModemCountersItem ? "RX frames"
                            : item == ModemTxCountItem ? "TX frames"
                            : item == ModemDropsItem ? "Drop/invalid" : "Queued";
        const unsigned count = item == ModemCountersItem ? stats.received
                               : item == ModemTxCountItem ? stats.transmitted
                               : item == ModemDropsItem ? stats.dropped + stats.rejected
                                                       : stats.queued;
        snprintf(value, sizeof(value), "%s: %u", label, count);
        break;
    }
    case ModemDelayItem:
    case ModemPersistenceItem:
    case ModemSlotItem:
    case ModemTailItem:
    case ModemDuplexItem:
    case ModemLevelItem: {
        const auto settings = modem_status().settings;
        const unsigned n = item == ModemDelayItem ? settings.txdelay
                           : item == ModemPersistenceItem ? settings.persistence
                           : item == ModemSlotItem ? settings.slot_time
                           : item == ModemTailItem ? settings.txtail
                           : item == ModemDuplexItem ? settings.full_duplex : settings.level;
        const char *label = item == ModemDelayItem ? "TX delay (10ms)"
                            : item == ModemPersistenceItem ? "Persistence"
                            : item == ModemSlotItem ? "Slot (10ms)"
                            : item == ModemTailItem ? "TX tail (10ms)"
                            : item == ModemDuplexItem ? "Ignore carrier" : "TX level (%)";
        snprintf(value, sizeof(value), "%s: %u", label, n);
        break;
    }
#endif
    case RadioItem:
        strcpy(value, "Radio");
        break;
    case DevelopmentItem:
        strcpy(value, "Development");
        break;
    case CodecStatsItem:
        strcpy(value, "Codec2 statistics");
        break;
    case RxPathItem:
        strcpy(value, "RX Path");
        break;
    case RxGainItem:
        strcpy(value, "RX Gain");
        break;
    case RxSquelchItem:
        strcpy(value, "RX Squelch");
        break;
    case FmWeakFilterItem: {
        static constexpr uint16_t bandwidth_hz[] = {1700, 2000, 2500, 3000, 3750, 4000, 4250, 4500};
        const unsigned hz = bandwidth_hz[state.fm_rx_controls.weak_filter] *
                            (config.bandwidth == Bandwidth::Wide ? 2 : 1);
        snprintf(value, sizeof(value), "FM weak BW: %u.%02uk", hz / 1000, hz % 1000 / 10);
        break;
    }
    case LnaPolarityItem:
        snprintf(value, sizeof(value), "Invert LNA GPIOs: %s", config.lna_inverted ? "on" : "off");
        break;
    case FmCtcssLevelItem:
        snprintf(value, sizeof(value), "FM CTCSS level: %u", state.config.fm_ctcss_level);
        break;
    case FmAfDacGainItem:
        snprintf(value, sizeof(value), "FM AF DAC: %u", state.fm_rx_controls.af_dac_gain);
        break;
    case ModeItem:
        snprintf(value, sizeof(value), "Mode: %s",
                 config.mode == Mode::FusionDn ? "Fusion DN" : mode_label(config.mode));
        break;
    case BandwidthItem:
        snprintf(value, sizeof(value), "BW: %s",
                 config.bandwidth == Bandwidth::Wide ? "25 kHz" : "12.5 kHz");
        break;
    case SquelchItem:
        snprintf(value, sizeof(value), "Squelch: %u", config.squelch);
        break;
    case PowerItem: {
        char power[16];
        ui_format_power(power, config.power_mw);
        snprintf(value, sizeof(value), "Power: %s", power);
        break;
    }
    case GainItem:
        snprintf(value, sizeof(value), "Gain: %u", config.gain);
        break;
    case RxToneItem:
    case TxToneItem: {
        const auto &tone = item == RxToneItem ? config.rx_tone : config.tx_tone;
        const char *name = item == RxToneItem ? "RX" : "TX";
        if (tone.kind == ToneKind::Dcs) {
            snprintf(value, sizeof(value), "%s: D%03o%s", name, tone.value,
                     tone.inverted ? "I" : "N");
        } else if (tone.kind == ToneKind::Ctcss) {
            snprintf(value, sizeof(value), "%s tone: %u.%u", name, tone.value / 10,
                     tone.value % 10);
        } else {
            snprintf(value, sizeof(value), "%s tone: off", name);
        }
        break;
    }
    case CallsignItem:
        strcpy(value, "Local callsign");
        break;
    case ChannelsItem:
        strcpy(value, "Channels");
        break;
    case BanksItem:
        strcpy(value, "Banks");
        break;
    case VfoStepItem:
        snprintf(value, sizeof(value), "VFO step %u.%03u kHz", step / 1000, step % 1000);
        break;
    case QuickControlsItem:
        strcpy(value, "Quick controls");
        break;
    case BacklightItem:
        strcpy(value, "Backlight");
        break;
    case OperatingItem:
        strcpy(value, "VFO / Memory");
        break;
    case FrequencyItem:
        strcpy(value, "VFO frequency");
        break;
    case SaveVfoItem:
        strcpy(value, "Save VFO as channel");
        break;
    case EditChannelItem:
        strcpy(value, state.selection.operating == Operating::Vfo ? "VFO Settings"
                                                                  : "Edit current channel");
        break;
    case AppearanceItem:
        strcpy(value, "Appearance");
        break;
    case TransmitLimitItem:
        if (config.transmit_limit_s) {
            snprintf(value, sizeof(value), "TX limit: %u s", config.transmit_limit_s);
        } else {
            strcpy(value, "TX limit: off");
        }
        break;
    case StatusItem:
        strcpy(value, "Status");
        break;
    default:
        strcpy(value, "BK4819 diagnostics");
        break;
    }
}

void UiModel::menu_page(UiListPage &page) const {
    page = {};
    strcpy(page.title, menu_group_ == 4 ? "FUSION DN TEST"
                       : menu_group_ == 3 ? "MODEM / AFSK1200"
                       : menu_group_ == 1 ? "RADIO"
                       : menu_group_ == 2 ? "DEVELOPMENT" : "MENU");
    strcpy(page.detail, state_.phase == RadioPhase::Transmitting ? "TX / read-only actions"
                        : selected_ == LnaPolarityItem           ? "Global / RX, TX and idle"
                        : selected_ == FmCtcssLevelItem          ? "Global / 0-127 / default 74"
                        : selected_ == FmWeakFilterItem || selected_ == FmAfDacGainItem
                            ? "FM RX test / until reboot"
                            : "Choose an action");
    if (menu_group_ == 4) {
        strcpy(page.detail, selected_ == FusionSourceItem ? "Mic live / tone reference 5 s"
            : selected_ == FusionCallsignItem ? "Global callsign / Radio menu"
            : selected_ == FusionLevelItem ? "RF amplitude / not speech gain"
            : selected_ == FusionMicGainItem ? "Codec input / 100% = original"
            : selected_ == FusionRxAudioItem ? "Off keeps frame decoding"
            : state_.fusion_enabled ? "Hold PTT to TX / BACK exits" : "Simplex / FT-5D bench test");
    }
    if (menu_group_ == 3) {
        snprintf(page.detail, sizeof(page.detail), "%u.%03u MHz / %s",
                 state_.config.rx_frequency_hz / 1000000,
                 state_.config.rx_frequency_hz % 1000000 / 1000,
                 state_.phase == RadioPhase::Transmitting ? "TX" : "RX");
    }
    for (unsigned position = 0; position < menu_count(menu_group_); ++position) {
        const unsigned item = menu_item_at(position, menu_group_);
        if (menu_available(item, state_.config.mode)) {
            if (item == selected_) {
                page.cursor = page.count;
            }
            ++page.count;
        }
    }
    const unsigned first = page.cursor / 4 * 4;
    unsigned index = 0;
    for (unsigned position = 0; position < menu_count(menu_group_); ++position) {
        const unsigned item = menu_item_at(position, menu_group_);
        if (!menu_available(item, state_.config.mode)) {
            continue;
        }
        if (index >= first && index < first + 4) {
            auto &row = page.rows[index - first];
            row.id = item;
            char value[28];
            auto displayed = state_;
            if (field_editing_ && item == selected_) {
                displayed.config = field_config_;
                displayed.fm_rx_controls = field_controls_;
                displayed.fusion_settings = field_fusion_;
            }
            menu_label(item, displayed, vfo_step_hz_, value);
#ifdef CONFIG_HT_MODEM
            if (field_editing_ && item == selected_ &&
                item >= ModemDelayItem && item <= ModemLevelItem) {
                snprintf(value, sizeof(value), "Value: %u", modem_field_);
            }
#endif
            snprintf(row.name, sizeof(row.name), "%.24s", value);
        }
        ++index;
    }
    page.ready = true;
}

void UiModel::menu_actions(const char *(&actions)[4]) const {
    actions[0] = actions[2] = actions[3] = "";
    actions[1] = "BACK";
    actions[2] = "P1 Prev page";
    actions[3] = "P2 Next page";
    if (menu_group_ == 4) {
        actions[1] = field_editing_ ? "BACK Cancel" : "BACK Exit";
        actions[0] = command_pending() || selected_ >= FusionStatusItem ? ""
                     : field_editing_ ? "OK Accept" : "OK Select";
        if (field_editing_ || state_.phase == RadioPhase::Transmitting) {
            actions[2] = actions[3] = "";
        }
        return;
    }
    if (selected_ == ModemEnabledItem && modem_enabled()) {
        actions[0] = "OK Disable";
        return;
    }
    if (command_pending() || appearance_pending_) {
        actions[1] = "";
        return;
    }
    if (selected_ == StatusItem) {
        actions[0] = "OK View";
        return;
    }
    if (state_.phase != RadioPhase::Receiving || radio_ptt_requested()) {
        actions[0] = actions[2] = actions[3] = "";
        return;
    }
    if (menu_inline(selected_)) {
        actions[0] = field_editing_ ? "OK Accept" : "OK Edit";
        if (field_editing_) {
            actions[2] = actions[3] = "";
        }
    } else {
        actions[0] = "OK Select";
    }
}
} // namespace ht
