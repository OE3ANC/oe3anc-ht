// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <ht/fusion.hpp>

namespace ht {
namespace fusion {
constexpr unsigned tx_samples = 4800;

// Single-owner streaming filter. Render preamble with a Frame filled with0x77.
// Keep history between frames. Level is nominal outer-symbol PCM amplitude;
// hardware deviation calibration and polarity belong to the caller.
class Modulator {
  public:
    void reset();
    void render(const Frame &frame, int16_t output[tx_samples], unsigned level = 10000,
                bool invert = false);

  private:
    float history_[9] = {};
    unsigned position_ = 0;
};

// Consecutive discriminator PCM at24kHz. Automatic polarity, DC and gain from
// each sync word; resynchronizes every100ms. No retained caller buffers/heap.
// Output has a normalized sync; its FICH/DCH still require decode/CRC checks.
class Demodulator {
  public:
    void reset();
    bool sample(int16_t input, Frame &output);

    bool locked() const {
        return receiving_;
    }

  private:
    float filter_[41] = {};
    unsigned filter_position_ = 0;
    float history_[100] = {};
    unsigned history_position_ = 0;
    unsigned samples_ = 0;
    unsigned pending_ = 0;
    unsigned best_time_ = 0;
    float next_symbol_ = 0;
    float previous_symbol_ = 0;
    unsigned symbols_ = 0;
    float best_error_ = 1.0f;
    float centre_ = 0;
    float step_ = 1;
    bool receiving_ = false;
    Frame frame_;
};
} // namespace fusion
} // namespace ht
