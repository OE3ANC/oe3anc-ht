// SPDX-License-Identifier: GPL-3.0-or-later
#include "menu.hpp"
#include <ht/ui.hpp>
#include <errno.h>
#include <string.h>

namespace ht {
void UiModel::capture_fusion_edit() {
    field_fusion_ = state_.fusion_settings;
    fusion_epoch_ = radio_fusion_epoch();
    fusion_ptt_sequence_ = radio_ptt_press_sequence();
    fusion_generation_ = state_.generation;
    fusion_revision_ = state_.configuration_revision;
    fusion_selection_ = state_.selection;
}

void UiModel::submit_fusion(bool enabled) {
    if (!valid_fusion_settings(field_fusion_)) {
        error_ = -EINVAL;
        return;
    }
    RadioCommand command;
    command.kind = CommandKind::Fusion;
    command.fusion_enabled = enabled;
    command.fusion_settings = field_fusion_;
    command.fusion_epoch = fusion_epoch_;
    command.fusion_ptt_sequence = fusion_ptt_sequence_;
    command.expected_generation = fusion_generation_;
    command.expected_revision = fusion_revision_;
    command.selection = fusion_selection_;
    submit(command);
}

bool UiModel::fusion_input(const UiInput &input, bool blocked, bool external_pending) {
    if (menu_group_ != 4 || (screen_ != UiScreen::Menu && screen_ != UiScreen::Callsign)) {
        return false;
    }
    if (!input.pressed || blocked) {
        return true;
    }
    // Exit is independent of the ordinary command queue and TX state. It also
    // invalidates an enable which has been queued but not applied yet.
    if (input.key == UiKey::Back) {
        if (screen_ == UiScreen::Callsign) {
            cancel_text();
        } else if (field_editing_) {
            field_editing_ = false;
        } else {
            radio_fusion_stop();
            menu_group_ = 2;
            selected_ = FusionItem;
        }
        return true;
    }
    if (screen_ == UiScreen::Menu && !field_editing_ && selected_ == FusionEnabledItem &&
        input.key == UiKey::Enter && state_.fusion_enabled) {
        radio_fusion_stop();
        return true;
    }
    if (external_pending || command_pending() || state_.phase != RadioPhase::Receiving ||
        radio_ptt_requested() ||
        state_.tx_warning || state_.tx_timed_out) {
        return true;
    }
    error_ = 0;
    if (screen_ == UiScreen::Callsign) {
        if (input.key == UiKey::Enter) {
            text_editor_.finish();
            memset(field_fusion_.callsign, 0, sizeof(field_fusion_.callsign));
            memcpy(field_fusion_.callsign, text_editor_.text(), text_editor_.length());
            submit_fusion(state_.fusion_enabled);
        } else {
            text_input(input);
        }
        return true;
    }
    if (field_editing_) {
        if (input.key == UiKey::Enter) {
            submit_fusion(state_.fusion_enabled);
            field_editing_ = false;
        } else if (input.key == UiKey::Up || input.key == UiKey::Down) {
            const int delta = input.key == UiKey::Up ? 1 : -1;
            auto &s = field_fusion_;
            uint8_t *number = selected_ == FusionTxDgidItem ? &s.tx_dgid
                              : selected_ == FusionRxDgidItem ? &s.rx_dgid
                              : selected_ == FusionLevelItem ? &s.level
                              : selected_ == FusionMicGainItem ? &s.mic_gain : nullptr;
            if (number) {
                const bool percent = selected_ == FusionLevelItem || selected_ == FusionMicGainItem;
                const int minimum = percent ? 1 : 0;
                const int maximum = percent ? 100 : 99;
                if (*number + delta >= minimum && *number + delta <= maximum) {
                    *number += delta;
                }
            } else if (selected_ == FusionSourceItem) {
                s.source = s.source == FusionSource::Tone ? FusionSource::Microphone
                                                        : FusionSource::Tone;
            } else if (selected_ == FusionRxFilterItem) {
                s.rx_dgid_check = !s.rx_dgid_check;
            } else if (selected_ == FusionRxAudioItem) {
                s.rx_audio = !s.rx_audio;
            } else if (selected_ == FusionPolarityItem) {
                s.invert = !s.invert;
            }
        }
        return true;
    }
    if (input.key == UiKey::Up || input.key == UiKey::Down || input.key == UiKey::Left ||
        input.key == UiKey::Right) {
        const int direction = input.key == UiKey::Up || input.key == UiKey::Left ? -1 : 1;
        const unsigned count = input.key == UiKey::Left || input.key == UiKey::Right ? 4 : 1;
        for (unsigned i = 0; i < count; ++i) {
            selected_ = menu_move(selected_, state_.config.mode, direction, 4);
        }
    } else if (input.key == UiKey::Enter && selected_ < FusionStatusItem) {
        capture_fusion_edit();
        if (selected_ == FusionEnabledItem) {
            submit_fusion(true);
        } else if (selected_ == FusionCallsignItem) {
            error_ = text_editor_.begin(TextKind::Callsign, field_fusion_.callsign);
            if (!error_) {
                text_ptt_sequence_ = fusion_ptt_sequence_;
                screen_ = UiScreen::Callsign;
            }
        } else {
            field_editing_ = true;
        }
    }
    return true;
}
} // namespace ht
