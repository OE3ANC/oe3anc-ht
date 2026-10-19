// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
#include <ht/fusion_mode.hpp>
#include <ht/fusion_modem.hpp>
#include <ht/fusion_codec.hpp>
#include <ht/ambe_codec.h>
#include <string.h>
#include <zephyr/kernel.h>

namespace ht {
namespace {
enum class Operation : uint8_t { None, Receive, Transmit };

struct Request {
    Operation operation = Operation::None;
    AudioSession session;
    FusionSettings settings;
    bool begin = false;
    bool finish = false;
};

static K_MUTEX_DEFINE(mutex);
static K_CONDVAR_DEFINE(changed);
static Request request;
static FusionStatus status;
static uint32_t revision;
static int64_t heartbeat;

#include "fusion_tone.inc"
struct Processing {
    fusion::Codec codec;
    fusion::Modulator modulator;
    fusion::Demodulator demodulator;
    fusion::Frame frame;
    fusion::Voice voice;
    int16_t output[fusion::tx_samples];
    int16_t speech[800];
    int16_t input[240];
    int64_t dc_accumulator = 0;
    int32_t dc_input = 0;
    int32_t dc_output = 0;
    bool codec_ready = false;
};
#ifdef CONFIG_BOARD_C62
static Processing processing __attribute__((section(".psram_section")));
#else
static Processing processing;
#endif

static void reset_status() {
    const auto previous = status;
    status = {};
    status.codec_error = previous.codec_error;
    status.codec_encode_available = previous.codec_encode_available;
    status.codec_decode_available = previous.codec_decode_available;
    status.encode_max_us = previous.encode_max_us;
    status.decode_max_us = previous.decode_max_us;
    status.codec_overruns = previous.codec_overruns;
    status.speaker_drops = previous.speaker_drops;
}

static void next_revision() {
    if (++revision == 0) {
        ++revision;
    }
}

static void fail_locked(int error) {
    if (!status.error) {
        reset_status();
        status.phase = FusionPhase::Fault;
        status.error = error < 0 ? error : -EIO;
        request = {};
        next_revision();
        k_condvar_broadcast(&changed);
    }
}

static void check_health() {
    if ((status.phase == FusionPhase::Starting || status.phase == FusionPhase::Receiving ||
         status.phase == FusionPhase::Transmitting) &&
        k_uptime_get() - heartbeat > 1000) {
        fail_locked(-ETIMEDOUT);
    }
}

static bool current(uint32_t job, bool *finish = nullptr) {
    k_mutex_lock(&mutex, K_FOREVER);
    const bool active = job == revision && !status.error;
    if (active) {
        heartbeat = k_uptime_get();
        if (finish) {
            *finish = request.finish;
        }
    }
    k_mutex_unlock(&mutex);
    return active;
}

static void publish_phase(uint32_t job, FusionPhase phase) {
    k_mutex_lock(&mutex, K_FOREVER);
    if (job == revision && !status.error) {
        status.phase = phase;
        heartbeat = k_uptime_get();
        k_condvar_broadcast(&changed);
    }
    k_mutex_unlock(&mutex);
}

static void codec_observation(uint32_t job, bool encode, uint32_t elapsed, bool ok) {
    k_mutex_lock(&mutex, K_FOREVER);
    if (job == revision) {
        auto &maximum = encode ? status.encode_max_us : status.decode_max_us;
        if (elapsed > maximum) {
            maximum = elapsed;
        }
        if (elapsed > 20000) {
            ++status.codec_overruns;
            if (!encode) {
                status.rx_audio_timing_muted = true;
            }
        }
        if (!ok) {
            status.codec_error = -ENOTSUP;
        }
    }
    k_mutex_unlock(&mutex);
}

static int send(uint32_t job, const Request &work) {
    if (!current(job)) {
        return -ECANCELED;
    }
    processing.modulator.render(processing.frame, processing.output, work.settings.level * 200,
                               work.settings.invert);
    // The transport accepts at most 1920 samples; a DN frame contains 4800.
    for (unsigned offset = 0; offset < fusion::tx_samples; offset += 960) {
        if (!current(job)) {
            return -ECANCELED;
        }
        const int error = audio_write(work.session, AudioOutput::Radio,
                                      processing.output + offset, 960, 200);
        if (error) {
            return error;
        }
    }
    return 0;
}

static int16_t microphone_sample(int16_t sample) {
    // Reference C62 DC pole 0.995, gain 1, no microphone oversampling.
    // Multiplication and explicit floor rounding avoid signed-shift UB.
    auto &p = processing;
    p.dc_accumulator -= p.dc_input;
    p.dc_input = static_cast<int32_t>(sample) * 32768;
    p.dc_accumulator += p.dc_input;
    p.dc_accumulator -= static_cast<int64_t>(164) * p.dc_output;
    const int64_t output =
        p.dc_accumulator >= 0 ? p.dc_accumulator / 32768 : -((-p.dc_accumulator + 32767) / 32768);
    p.dc_output = static_cast<int32_t>(output);
    return output < INT16_MIN ? INT16_MIN : output > INT16_MAX ? INT16_MAX : output;
}

static int transmit(uint32_t job, const Request &work) {
    auto &p = processing;
    p.modulator.reset();
    p.dc_accumulator = p.dc_input = p.dc_output = 0;
    publish_phase(job, FusionPhase::Prepared);
    k_mutex_lock(&mutex, K_FOREVER);
    while (job == revision && !request.begin && !status.error) {
        k_condvar_wait(&changed, &mutex, K_FOREVER);
    }
    const bool active = job == revision && !status.error;
    k_mutex_unlock(&mutex);
    if (!active) {
        return -ECANCELED;
    }
    publish_phase(job, FusionPhase::Transmitting);
    memset(p.frame.bytes, 0x77, sizeof(p.frame.bytes));
    int error = send(job, work);
    if (!error) {
        error = send(job, work);
    }
    p.voice = {};
    fusion::encode(fusion::Kind::Header, work.settings.callsign, "ALL", work.settings.tx_dgid,
                   0, p.voice, p.frame);
    if (!error) {
        error = send(job, work);
    }
    unsigned number = 0;
    unsigned tone = 0;
    while (!error) {
        bool last = false;
        if (!current(job, &last)) {
            return -ECANCELED;
        }
        if (last || (work.settings.source == FusionSource::Tone && tone == 250)) {
            break;
        }
        for (unsigned block = 0; block < fusion::voice_blocks; ++block) {
            if (work.settings.source == FusionSource::Tone) {
                for (unsigned bit = 0; bit < fusion::voice_bits; ++bit) {
                    p.voice.bits[block][bit] = (tone_bits[tone][bit / 8] >> (7 - bit % 8)) & 1;
                }
                ++tone;
            } else {
                error = audio_read(work.session, AudioInput::Microphone, p.speech, 160, 100);
                if (error || !current(job, &last)) {
                    return error ? error : -ECANCELED;
                }
                for (unsigned i = 0; i < 160; ++i) {
                    // Attenuate speech independently of the C4FM symbol amplitude.
                    p.speech[i] = static_cast<int32_t>(microphone_sample(p.speech[i])) *
                                  work.settings.mic_gain / 100;
                }
                const uint32_t began = k_cycle_get_32();
                const bool ok = p.codec.encode(p.speech, p.voice.bits[block]);
                const uint32_t elapsed = k_cyc_to_us_floor32(k_cycle_get_32() - began);
                codec_observation(job, true, elapsed, ok);
                if (!ok || elapsed > 20000) {
                    // Unsupported/slow live encoding ends this transmission; metadata RX
                    // and the preencoded source remain available without a transport fault.
                    last = true;
                    break;
                }
            }
        }
        if (last) {
            break;
        }
        fusion::encode(fusion::Kind::Communication, work.settings.callsign, "ALL",
                       work.settings.tx_dgid, number, p.voice, p.frame);
        error = send(job, work);
        number = (number + 1) % 7;
    }
    if (!error) {
        fusion::encode(fusion::Kind::Terminator, work.settings.callsign, "ALL",
                       work.settings.tx_dgid, 0, p.voice, p.frame);
        error = send(job, work);
    }
    if (!error && current(job)) {
        error = audio_drain(work.session, AudioOutput::Radio, 500);
    }
    if (!error && current(job)) {
        publish_phase(job, FusionPhase::Finished);
    }
    return error;
}

static int receive(uint32_t job, const Request &work) {
    auto &p = processing;
    p.demodulator.reset();
    int64_t last_frame = 0;
    bool audio_enabled = work.settings.rx_audio && p.codec_ready &&
                         (p.codec.capabilities() & HT_AMBE_CAP_DECODE);
    publish_phase(job, FusionPhase::Receiving);
    while (current(job)) {
        int error = audio_read(work.session, AudioInput::Radio, p.input, 240, 100);
        if (error) {
            return error;
        }
        if (!current(job)) {
            return -ECANCELED;
        }
        for (const auto sample : p.input) {
            if (!p.demodulator.sample(sample, p.frame)) {
                continue;
            }
            fusion::Metadata metadata;
            const bool decoded = fusion::decode(p.frame, metadata, p.voice);
            const bool accepted = decoded && (!work.settings.rx_dgid_check ||
                                              metadata.dgid == work.settings.rx_dgid);
            k_mutex_lock(&mutex, K_FOREVER);
            if (job == revision) {
                if (!decoded) {
                    ++status.bad_frames;
                } else {
                    ++status.frames;
                    status.corrected_triplets += metadata.corrected_triplets;
                    status.data_crc_errors += !metadata.data_valid;
                    if (accepted) {
                        last_frame = k_uptime_get();
                        status.rx_active = metadata.kind != fusion::Kind::Terminator;
                        status.dgid = metadata.dgid;
                        if (metadata.source_valid) {
                            memcpy(status.callsign, metadata.source, sizeof(status.callsign));
                        }
                    }
                }
            }
            k_mutex_unlock(&mutex);
            if (!accepted) {
                continue;
            }
            if (metadata.kind == fusion::Kind::Header) {
                p.codec.reset();
            }
            if (!metadata.voice_present || !audio_enabled) {
                continue;
            }
            for (unsigned block = 0; block < fusion::voice_blocks; ++block) {
                const uint32_t began = k_cycle_get_32();
                const bool ok = p.codec.decode(p.voice.bits[block], p.speech + block * 160);
                const uint32_t elapsed = k_cyc_to_us_floor32(k_cycle_get_32() - began);
                codec_observation(job, false, elapsed, ok);
                if (elapsed > 20000) {
                    audio_enabled = false;
                    break;
                }
            }
            if (!current(job)) {
                return -ECANCELED;
            }
            if (audio_enabled) {
                // Never stall discriminator draining behind speaker playback.
                error = audio_write(work.session, AudioOutput::Speaker, p.speech, 800, 0);
                if (error && error != -EAGAIN) {
                    return error;
                }
                if (error == -EAGAIN) {
                    k_mutex_lock(&mutex, K_FOREVER);
                    if (job == revision) {
                        ++status.speaker_drops;
                    }
                    k_mutex_unlock(&mutex);
                }
            }
        }
        k_mutex_lock(&mutex, K_FOREVER);
        if (job == revision && k_uptime_get() - last_frame > 400) {
            status.rx_active = false;
        }
        k_mutex_unlock(&mutex);
    }
    return -ECANCELED;
}

static void worker(void *, void *, void *) {
#ifdef CONFIG_THREAD_NAME
    k_thread_name_set(k_current_get(), "fusion");
#endif
    uint32_t previous = 0;
    while (true) {
        k_mutex_lock(&mutex, K_FOREVER);
        while (revision == previous || request.operation == Operation::None) {
            k_condvar_wait(&changed, &mutex, K_FOREVER);
        }
        const uint32_t job = revision;
        const Request work = request;
        previous = job;
        k_mutex_unlock(&mutex);
        if (!processing.codec_ready) {
            processing.codec_ready = processing.codec.init();
        }
        processing.codec.reset();
        k_mutex_lock(&mutex, K_FOREVER);
        if (job == revision) {
            const uint32_t capabilities = processing.codec.capabilities();
            status.codec_encode_available = processing.codec_ready &&
                                             (capabilities & HT_AMBE_CAP_ENCODE);
            status.codec_decode_available = processing.codec_ready &&
                                             (capabilities & HT_AMBE_CAP_DECODE);
            status.codec_error = processing.codec_ready ? 0 : processing.codec.error();
            if (work.operation == Operation::Transmit &&
                work.settings.source == FusionSource::Microphone &&
                !status.codec_encode_available) {
                if (!status.codec_error) {
                    status.codec_error = -ENOTSUP;
                }
                // An absent encoder is a capability limit, not a transport fault.
                request = {};
                status.phase = FusionPhase::Idle;
                k_condvar_broadcast(&changed);
                k_mutex_unlock(&mutex);
                continue;
            }
        }
        k_mutex_unlock(&mutex);
        int error = current(job)
                        ? (work.operation == Operation::Receive ? receive(job, work)
                                                               : transmit(job, work))
                        : -ECANCELED;
        k_mutex_lock(&mutex, K_FOREVER);
        if (job == revision && error) {
            if (error == -ECANCELED) {
                // The controller may invalidate audio just before cancelling
                // processing. That ordinary stop is not a reboot-only fault.
                reset_status();
                request = {};
                next_revision();
                k_condvar_broadcast(&changed);
            } else {
                fail_locked(error);
            }
        }
        k_mutex_unlock(&mutex);
    }
}

K_THREAD_DEFINE(worker_thread, 16384, worker, nullptr, nullptr, nullptr, 7, 0, 0);

static int start(Operation operation, AudioSession session, const FusionSettings &settings) {
    if (!session.id || !valid_fusion_settings(settings) ||
        (operation == Operation::Transmit && !settings.callsign[0])) {
        return -EINVAL;
    }
    k_mutex_lock(&mutex, K_FOREVER);
    check_health();
    if (status.error) {
        const int error = status.error;
        k_mutex_unlock(&mutex);
        return error;
    }
    request = {};
    request.operation = operation;
    request.session = session;
    request.settings = settings;
    reset_status();
    status.phase = FusionPhase::Starting;
    heartbeat = k_uptime_get();
    next_revision();
    const uint32_t job = revision;
    k_condvar_broadcast(&changed);
    const int64_t deadline = heartbeat + 1000;
    while (job == revision && status.phase == FusionPhase::Starting) {
        const int64_t remaining = deadline - k_uptime_get();
        if (remaining <= 0) {
            fail_locked(-ETIMEDOUT);
            break;
        }
        k_condvar_wait(&changed, &mutex, K_MSEC(remaining));
    }
    const int error = status.error ? status.error : job != revision ? -ECANCELED
                      : operation == Operation::Transmit && status.phase == FusionPhase::Idle
                          ? status.codec_error : 0;
    k_mutex_unlock(&mutex);
    return error;
}
} // namespace

int fusion_receive(AudioSession session, const FusionSettings &settings) {
    return start(Operation::Receive, session, settings);
}

int fusion_prepare_transmit(AudioSession session, const FusionSettings &settings) {
    return start(Operation::Transmit, session, settings);
}

int fusion_begin_transmit() {
    k_mutex_lock(&mutex, K_FOREVER);
    check_health();
    const int error = status.error ? status.error
                      : status.phase != FusionPhase::Prepared ? -EINVAL
                                                              : 0;
    if (!error) {
        request.begin = true;
        status.phase = FusionPhase::Transmitting;
        heartbeat = k_uptime_get();
        k_condvar_broadcast(&changed);
    }
    k_mutex_unlock(&mutex);
    return error;
}

int fusion_finish_transmit() {
    k_mutex_lock(&mutex, K_FOREVER);
    check_health();
    const int error = status.error ? status.error
                      : status.phase == FusionPhase::Transmitting ||
                                status.phase == FusionPhase::Finished
                          ? 0
                          : -EINVAL;
    if (!error) {
        request.finish = true;
    }
    k_mutex_unlock(&mutex);
    return error;
}

void fusion_cancel() {
    k_mutex_lock(&mutex, K_FOREVER);
    request = {};
    next_revision();
    if (!status.error) {
        reset_status();
    }
    k_condvar_broadcast(&changed);
    k_mutex_unlock(&mutex);
}

FusionStatus fusion_status() {
    k_mutex_lock(&mutex, K_FOREVER);
    check_health();
    const auto result = status;
    k_mutex_unlock(&mutex);
    return result;
}
} // namespace ht
