// SPDX-License-Identifier: GPL-3.0-or-later
// C4FM dibit levels and RRC beta0.2 follow MMDVM YSFTX.cpp (see README).
#include <ht/fusion_modem.hpp>
#include <math.h>
#include <string.h>

namespace ht {
namespace fusion {
namespace {
constexpr float tx_taps[81] = {
    0.0273581115f,  0.0190617252f,  0.0070635427f,  -0.0075369306f, -0.0231679822f, -0.0379343591f,
    -0.0498223859f, -0.0569413909f, -0.0577750618f, -0.0514128374f, -0.0377312525f, -0.0174985561f,
    0.0076172472f,  0.0351470884f,  0.0620248049f,  0.0848826363f,  0.1004128792f,  0.1057607842f,
    0.0989075145f,  0.0789999118f,  0.0465864194f,  0.0037257690f,  -0.0460535952f, -0.0979509333f,
    -0.1462389372f, -0.1847331396f, -0.2073460175f, -0.2086758164f, -0.1845738160f, -0.1326330018f,
    -0.0525461921f, 0.0537077188f,  0.1818755267f,  0.3256472245f,  0.4770672269f,  0.6271081565f,
    0.7663595022f,  0.8857712693f,  0.9773862095f,  1.0349940969f,  1.0546479089f,  1.0349940969f,
    0.9773862095f,  0.8857712693f,  0.7663595022f,  0.6271081565f,  0.4770672269f,  0.3256472245f,
    0.1818755267f,  0.0537077188f,  -0.0525461921f, -0.1326330018f, -0.1845738160f, -0.2086758164f,
    -0.2073460175f, -0.1847331396f, -0.1462389372f, -0.0979509333f, -0.0460535952f, 0.0037257690f,
    0.0465864194f,  0.0789999118f,  0.0989075145f,  0.1057607842f,  0.1004128792f,  0.0848826363f,
    0.0620248049f,  0.0351470884f,  0.0076172472f,  -0.0174985561f, -0.0377312525f, -0.0514128374f,
    -0.0577750618f, -0.0569413909f, -0.0498223859f, -0.0379343591f, -0.0231679822f, -0.0075369306f,
    0.0070635427f,  0.0190617252f,  0.0273581115f};
constexpr float rx_taps[41] = {
    0.0273581115f,  0.0070635427f,  -0.0231679822f, -0.0498223859f, -0.0577750618f, -0.0377312525f,
    0.0076172472f,  0.0620248049f,  0.1004128792f,  0.0989075145f,  0.0465864194f,  -0.0460535952f,
    -0.1462389372f, -0.2073460175f, -0.1845738160f, -0.0525461921f, 0.1818755267f,  0.4770672269f,
    0.7663595022f,  0.9773862095f,  1.0546479089f,  0.9773862095f,  0.7663595022f,  0.4770672269f,
    0.1818755267f,  -0.0525461921f, -0.1845738160f, -0.2073460175f, -0.1462389372f, -0.0460535952f,
    0.0465864194f,  0.0989075145f,  0.1004128792f,  0.0620248049f,  0.0076172472f,  -0.0377312525f,
    -0.0577750618f, -0.0498223859f, -0.0231679822f, 0.0070635427f,  0.0273581115f};
// MMDVM mapping: 00=-1,01=-3,10=+1,11=+3.
constexpr int levels[] = {-1, -3, 1, 3};
constexpr uint8_t sync[] = {0xd4, 0x71, 0xc9, 0x63, 0x4d};

int sync_level(unsigned i) {
    return levels[(sync[i / 4] >> (6 - 2 * (i % 4))) & 3];
}
} // namespace

void Modulator::reset() {
    memset(history_, 0, sizeof(history_));
    position_ = 0;
}

void Modulator::render(const Frame &frame, int16_t output[tx_samples], unsigned level,
                       bool invert) {
    const float gain = float((level < 18000u ? level : 18000u)) / 3.0f * (invert ? -1.0f : 1.0f);
    for (unsigned symbol = 0; symbol < 480; ++symbol) {
        position_ = (position_ + 8) % 9;
        history_[position_] =
            levels[(frame.bytes[symbol / 4] >> (6 - 2 * (symbol % 4))) & 3] * gain;
        for (unsigned phase = 0; phase < 10; ++phase) {
            float value = 0;
            for (unsigned tap = phase, past = 0; tap < 81; tap += 10, ++past) {
                value += history_[(position_ + past) % 9] * tx_taps[tap];
            }
            output[symbol * 10 + phase] =
                int16_t((value < -32767 ? -32767 : (value > 32767 ? 32767 : value)));
        }
    }
}

void Demodulator::reset() {
    *this = Demodulator{};
}

bool Demodulator::sample(int16_t input, Frame &output) {
    filter_position_ = (filter_position_ + 40) % 41;
    filter_[filter_position_] = input;
    float value = 0;
    for (unsigned i = 0; i < 41; ++i) {
        value += filter_[(filter_position_ + i) % 41] * rx_taps[i] / 5;
    }
    history_[history_position_] = value;
    const unsigned current = history_position_;
    history_position_ = (history_position_ + 1) % 100;
    ++samples_;
    // Keep float interpolation times precise during long idle/RX sessions.
    // History indices are independent; no samples or sync search are discarded.
    if (samples_ > 10000 && !receiving_ && !pending_) {
        samples_ = 140;
    }
    if (receiving_) {
        if (float(samples_) < next_symbol_ + 1) {
            return false;
        }
        // Interpolate the decision and half-symbol sample for a Gardner loop.
        // This bounds drift within a100ms frame instead of relying on RF/PCM
        // clocks matching. Sync acquisition resets phase on every frame.
        const auto at = [&](float time) {
            const unsigned whole = unsigned(time);
            const float fraction = time - whole;
            const unsigned back = samples_ - whole;
            const float before = history_[(current + 100 - back) % 100];
            const float after = history_[(current + 101 - back) % 100];
            return ((before + (after - before) * fraction) - centre_) / step_;
        };
        const float normalized = at(next_symbol_);
        const float middle = at(next_symbol_ - 2.5f);
        const unsigned dibit =
            normalized >= 0 ? (normalized > 2 ? 3 : 2) : (normalized < -2 ? 1 : 0);
        frame_.bytes[symbols_ / 4] |= dibit << (6 - 2 * (symbols_ % 4));
        ++symbols_;
        float timing = middle * (previous_symbol_ - normalized) / 9;
        timing = timing < -1 ? -1 : (timing > 1 ? 1 : timing);
        next_symbol_ += 5 + 0.15f * timing;
        previous_symbol_ = normalized;
        if (symbols_ == 480) {
            output = frame_;
            receiving_ = false;
            return true;
        }
        return false;
    }
    if (samples_ < 140) {
        return false;
    }
    // Least-squares fit y = centre + step*known_sync, both polarities.
    float sum_x = 0, sum_y = 0, sum_xx = 0, sum_xy = 0;
    for (unsigned i = 0; i < 20; ++i) {
        const float x = sync_level(i);
        const float y = history_[(current + 100 - (19 - i) * 5) % 100];
        sum_x += x;
        sum_y += y;
        sum_xx += x * x;
        sum_xy += x * y;
    }
    const float step = (sum_xy - sum_x * sum_y / 20) / (sum_xx - sum_x * sum_x / 20);
    const float centre = (sum_y - step * sum_x) / 20;
    float error = 1;
    if (fabsf(step) >= 50) {
        float residual = 0;
        for (unsigned i = 0; i < 20; ++i) {
            const float y = history_[(current + 100 - (19 - i) * 5) % 100];
            const float delta = (y - centre) / step - sync_level(i);
            residual += delta * delta;
        }
        error = residual / 20;
    }
    if (!pending_ && error < 0.4f) {
        pending_ = 1;
        best_error_ = error;
        best_time_ = samples_;
        centre_ = centre;
        step_ = step;
    } else if (pending_) {
        ++pending_;
        if (error < best_error_) {
            best_error_ = error;
            best_time_ = samples_;
            centre_ = centre;
            step_ = step;
        }
        if (pending_ >= 5) {
            pending_ = 0;
            receiving_ = true;
            next_symbol_ = best_time_ + 5;
            previous_symbol_ = sync_level(19);
            symbols_ = 20;
            frame_ = Frame{};
            memcpy(frame_.bytes, sync, 5);
        }
    }
    return false;
}
} // namespace fusion
} // namespace ht
