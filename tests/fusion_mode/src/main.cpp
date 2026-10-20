// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
#include <ht/audio_backend.h>
#include <ht/fusion_mode.hpp>
#include <ht/fusion_codec.hpp>
#include <zephyr/sys/atomic.h>
#include <ht/fusion_modem.hpp>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/ztest.h>

using namespace ht;
#include "../../../modules/modes/fusion_tone.inc"

// Inject one slow decode or full speaker queue without changing production code.
static atomic_t slow_decode, reject_speaker;
static atomic_t capture_encode;
static int16_t encoded_pcm[160];
extern "C" bool __real__ZN2ht6fusion5Codec6encodeEPKsPh(
    fusion::Codec *, const int16_t *, uint8_t *);
extern "C" bool __wrap__ZN2ht6fusion5Codec6encodeEPKsPh(
    fusion::Codec *codec, const int16_t *pcm, uint8_t *bits) {
    if (atomic_get(&capture_encode) == 1) {
        memcpy(encoded_pcm, pcm, sizeof(encoded_pcm));
        atomic_clear(&capture_encode);
    }
    return __real__ZN2ht6fusion5Codec6encodeEPKsPh(codec, pcm, bits);
}
extern "C" bool __real__ZN2ht6fusion5Codec6decodeEPKhPs(
    fusion::Codec *, const uint8_t *, int16_t *);
extern "C" bool __wrap__ZN2ht6fusion5Codec6decodeEPKhPs(
    fusion::Codec *codec, const uint8_t *bits, int16_t *pcm) {
    if (atomic_cas(&slow_decode, 1, 0)) {
        k_sleep(K_MSEC(25));
    }
    return __real__ZN2ht6fusion5Codec6decodeEPKhPs(codec, bits, pcm);
}
extern "C" int __real__ZN2ht11audio_writeENS_12AudioSessionENS_11AudioOutputEPKsmj(
    AudioSession, AudioOutput, const int16_t *, size_t, uint32_t);
extern "C" int __wrap__ZN2ht11audio_writeENS_12AudioSessionENS_11AudioOutputEPKsmj(
    AudioSession session, AudioOutput output, const int16_t *pcm, size_t count, uint32_t timeout) {
    if (output == AudioOutput::Speaker && atomic_cas(&reject_speaker, 1, 0)) {
        return -EAGAIN;
    }
    return __real__ZN2ht11audio_writeENS_12AudioSessionENS_11AudioOutputEPKsmj(
        session, output, pcm, count, timeout);
}

static K_MUTEX_DEFINE(io_mutex);
static bool capture, playback, feed_rx, drop_capture, drop_playback;
static size_t input_position, radio_count, speaker_nonzero;
static const int16_t *rx_samples;
static size_t rx_count = 4800;
static int16_t generated_rx[20000];
static fusion::Modulator modulator;
static int16_t modulated[4800];
static int16_t stereo_input[960], stereo_output[960], radio_samples[300000];
static int64_t next_poll;
static uint32_t tail_calls;

extern "C" int ht_audio_backend_open() {
    return 0;
}

extern "C" int ht_audio_backend_set_running(bool input, bool output) {
    k_mutex_lock(&io_mutex, K_FOREVER);
    capture = input;
    playback = output;
    next_poll = k_uptime_get() + 10;
    k_mutex_unlock(&io_mutex);
    return 0;
}

extern "C" int ht_audio_backend_poll(uint32_t session) {
    k_mutex_lock(&io_mutex, K_FOREVER);
    if (k_uptime_get() < next_poll) {
        k_mutex_unlock(&io_mutex);
        return 0;
    }
    next_poll += 10;
    int error = 0;
    if (capture && !drop_capture) {
        memset(stereo_input, 0, sizeof(stereo_input));
        for (unsigned i = 0; i < 480; ++i) {
            stereo_input[2 * i] = 8000; // Nonzero microphone DC exercises the reference blocker.
            if (feed_rx && input_position / 2 < rx_count) {
                stereo_input[2 * i + 1] = rx_samples[input_position / 2];
            }
            ++input_position;
        }
        error = ht_audio_capture(session, stereo_input, 480, 2, 0, 1);
    }
    if (!error && playback && !drop_playback) {
        error = ht_audio_playback(session, stereo_output, 480);
        if (!error) {
            for (unsigned i = 0; i < 480; ++i) {
                speaker_nonzero += stereo_output[2 * i] != 0;
                if (radio_count < 300000) {
                    radio_samples[radio_count++] = stereo_output[2 * i + 1];
                }
            }
        }
    }
    k_mutex_unlock(&io_mutex);
    return error;
}

extern "C" int ht_audio_backend_tail_ms(uint32_t *delay) {
    k_mutex_lock(&io_mutex, K_FOREVER);
    ++tail_calls;
    k_mutex_unlock(&io_mutex);
    *delay = 30;
    return 0;
}

static void *setup() {
    zassert_ok(audio_start());
    return nullptr;
}

static void before(void *) {
    audio_cancel();
    fusion_cancel();
    k_mutex_lock(&io_mutex, K_FOREVER);
    atomic_clear(&slow_decode);
    atomic_clear(&capture_encode);
    atomic_clear(&reject_speaker);
    feed_rx = drop_capture = drop_playback = false;
    rx_samples = generated_rx;
    rx_count = 0;
    input_position = radio_count = speaker_nonzero = tail_calls = 0;
    k_mutex_unlock(&io_mutex);
}

static void after(void *) {
    audio_cancel();
    fusion_cancel();
}

static AudioSession route(bool transmit, bool microphone = false) {
    AudioRoutes routes;
    if (transmit) {
        routes.input_rate[0] = microphone ? 8000 : 0;
        routes.output[1] = AudioSource::Buffer;
        routes.output_rate[1] = 48000;
    } else {
        routes.input_rate[1] = 24000;
        routes.output[0] = AudioSource::Buffer;
        routes.output_rate[0] = 8000;
    }
    AudioSession session;
    zassert_ok(audio_route(routes, session));
    return session;
}

static FusionStatus wait_phase(FusionPhase phase) {
    for (unsigned i = 0; i < 1500; ++i) {
        const auto status = fusion_status();
        if (status.phase == phase) {
            return status;
        }
        zassert_ok(status.error);
        k_sleep(K_MSEC(10));
    }
    zassert_unreachable("worker phase timeout");
    return {};
}

ZTEST(fusion_mode, test_reference_tx_frames_and_termination_drain) {
    FusionSettings settings;
    settings.source = FusionSource::Tone;
    settings.tx_dgid = 42;
    zassert_ok(fusion_prepare_transmit(route(true), settings));
    zassert_equal(fusion_status().phase, FusionPhase::Prepared);
    zassert_ok(fusion_begin_transmit());
    k_sleep(K_MSEC(420));
    zassert_ok(fusion_finish_transmit());
    wait_phase(FusionPhase::Finished);
    fusion::Demodulator demodulator;
    fusion::Frame frame;
    fusion::Voice voice;
    fusion::Metadata metadata;
    unsigned headers = 0, communications = 0, terminators = 0;
    k_mutex_lock(&io_mutex, K_FOREVER);
    for (size_t i = 0; i < radio_count; i += 2) {
        if (demodulator.sample(radio_samples[i], frame) && fusion::decode(frame, metadata, voice)) {
            zassert_equal(metadata.dgid, 42);
            headers += metadata.kind == fusion::Kind::Header;
            communications += metadata.kind == fusion::Kind::Communication;
            terminators += metadata.kind == fusion::Kind::Terminator;
        }
    }
    zassert_equal(tail_calls, 1);
    k_mutex_unlock(&io_mutex);
    zassert_equal(headers, 1);
    zassert_true(communications >= 1);
    zassert_equal(terminators, 1);
}

static void append_frame(const fusion::Frame &frame) {
    modulator.render(frame, modulated);
    for (unsigned i = 0; i < 4800; i += 2) {
        generated_rx[rx_count++] = modulated[i];
    }
}

ZTEST(fusion_mode, test_metadata_without_audio_and_dgid_filter) {
    modulator.reset();
    fusion::Frame frame;
    fusion::Voice voice;
    memset(frame.bytes, 0x77, sizeof(frame.bytes));
    append_frame(frame);
    zassert_true(fusion::encode(fusion::Kind::Header, "FT5D", "ALL", 17, 0, voice, frame));
    append_frame(frame);
    zassert_true(fusion::encode(fusion::Kind::Communication, "FT5D", "ALL", 17, 0, voice, frame));
    append_frame(frame);
    memset(frame.bytes, 0x77, sizeof(frame.bytes));
    append_frame(frame);
    fusion::Demodulator probe;
    fusion::Frame observed;
    unsigned found = 0;
    for (unsigned i = 0; i < rx_count; ++i) {
        found += probe.sample(generated_rx[i], observed);
    }
    zassert_equal(found, 2, "fixture sync frames %u", found);
    FusionSettings settings;
    settings.rx_audio = false;
    zassert_ok(fusion_receive(route(false), settings));
    k_mutex_lock(&io_mutex, K_FOREVER);
    input_position = 0;
    feed_rx = true;
    k_mutex_unlock(&io_mutex);
    for (unsigned i = 0; i < 150 && fusion_status().frames < 2; ++i) {
        k_sleep(K_MSEC(10));
    }
    auto status = fusion_status();
    zassert_true(status.frames >= 2, "frames %u bad %u error %d",
                 status.frames, status.bad_frames, status.error);
    zassert_true(status.rx_active);
    zassert_equal(status.dgid, 17);
    zassert_equal(strcmp(status.callsign, "FT5D"), 0);
    zassert_equal(speaker_nonzero, 0);
    audio_cancel();
    fusion_cancel();
    feed_rx = false;
    settings.rx_dgid_check = true;
    settings.rx_dgid = 18;
    zassert_ok(fusion_receive(route(false), settings));
    k_mutex_lock(&io_mutex, K_FOREVER);
    input_position = 0;
    feed_rx = true;
    k_mutex_unlock(&io_mutex);
    for (unsigned i = 0; i < 150 && fusion_status().frames < 2; ++i) {
        k_sleep(K_MSEC(10));
    }
    status = fusion_status();
    zassert_true(status.frames >= 2, "frames %u bad %u error %d",
                 status.frames, status.bad_frames, status.error);
    zassert_false(status.rx_active);
    zassert_equal(status.callsign[0], 0);
}

ZTEST(fusion_mode, test_invalid_settings_cancel_and_microphone_codec) {
    if (!IS_ENABLED(CONFIG_HT_AMBE_CODEC_TEST_PROVIDER)) {
        ztest_test_skip();
        return;
    }
    auto session = route(true, true);
    FusionSettings settings;
    settings.level = 0;
    zassert_equal(fusion_prepare_transmit(session, settings), -EINVAL);
    settings.level = 50;
    settings.mic_gain = 0;
    zassert_equal(fusion_prepare_transmit(session, settings), -EINVAL);
    settings.mic_gain = 101;
    zassert_equal(fusion_prepare_transmit(session, settings), -EINVAL);
    settings.mic_gain = 25;
    zassert_ok(fusion_prepare_transmit(session, settings));
    audio_cancel();
    fusion_cancel();
    zassert_equal(fusion_status().phase, FusionPhase::Idle);
    zassert_equal(fusion_begin_transmit(), -EINVAL);
    session = route(true, true);
    zassert_ok(fusion_prepare_transmit(session, settings));
    zassert_ok(fusion_begin_transmit());
    k_sleep(K_MSEC(450));
    zassert_ok(fusion_finish_transmit());
    wait_phase(FusionPhase::Finished);
    zassert_ok(fusion_status().codec_error);
    zassert_equal(tail_calls, 1);
}

ZTEST(fusion_mode, test_microphone_gain_scales_codec_input) {
    if (!IS_ENABLED(CONFIG_HT_AMBE_CODEC_TEST_PROVIDER)) {
        ztest_test_skip();
        return;
    }
    int16_t original[160];
    for (unsigned run = 0; run < 2; ++run) {
        FusionSettings settings;
        settings.mic_gain = run ? 25 : 100;
        zassert_ok(fusion_prepare_transmit(route(true, true), settings));
        atomic_set(&capture_encode, 1);
        zassert_ok(fusion_begin_transmit());
        for (unsigned i = 0; i < 150 && atomic_get(&capture_encode); ++i) {
            k_sleep(K_MSEC(10));
        }
        zassert_equal(atomic_get(&capture_encode), 0);
        if (!run) {
            memcpy(original, encoded_pcm, sizeof(original));
        } else {
            unsigned nonzero = 0;
            for (unsigned i = 0; i < 160; ++i) {
                zassert_equal(encoded_pcm[i], original[i] / 4, "sample %u", i);
                nonzero += original[i] != 0;
            }
            zassert_true(nonzero > 0);
        }
        audio_cancel();
        fusion_cancel();
    }
}

static void receive_voice(bool slow = false, bool drop = false) {
    modulator.reset();
    fusion::Frame frame;
    fusion::Voice voice;
    memset(frame.bytes, 0x77, sizeof(frame.bytes));
    append_frame(frame);
    zassert_true(fusion::encode(fusion::Kind::Header, "FT5D", "ALL", 0, 0, voice, frame));
    append_frame(frame);
    for (unsigned block = 0; block < 5; ++block) {
        for (unsigned bit = 0; bit < 49; ++bit) {
            voice.bits[block][bit] = (tone_bits[block][bit / 8] >> (7 - bit % 8)) & 1;
        }
    }
    zassert_true(fusion::encode(fusion::Kind::Communication, "FT5D", "ALL", 0, 0, voice, frame));
    append_frame(frame);
    memset(frame.bytes, 0x77, sizeof(frame.bytes));
    append_frame(frame);
    zassert_ok(fusion_receive(route(false), {}));
    const auto baseline = fusion_status();
    atomic_set(&slow_decode, slow);
    atomic_set(&reject_speaker, drop);
    k_mutex_lock(&io_mutex, K_FOREVER);
    input_position = 0;
    feed_rx = true;
    k_mutex_unlock(&io_mutex);
    for (unsigned i = 0; i < 150 && fusion_status().frames < 2; ++i) {
        k_sleep(K_MSEC(10));
    }
    zassert_true(fusion_status().frames >= 2);
    k_sleep(K_MSEC(120));
    k_mutex_lock(&io_mutex, K_FOREVER);
    const bool audible = speaker_nonzero > 0;
    k_mutex_unlock(&io_mutex);
    zassert_equal(audible, !slow && !drop);
    const auto result = fusion_status();
    zassert_ok(result.codec_error);
    zassert_equal(result.rx_audio_timing_muted, slow);
    zassert_equal(result.speaker_drops, baseline.speaker_drops + drop);
    zassert_equal(result.codec_overruns, baseline.codec_overruns + slow);
    if (slow) {
        zassert_true(result.decode_max_us >= 25000);
        audio_cancel();
        fusion_cancel();
        zassert_ok(fusion_receive(route(false), {}));
        zassert_false(fusion_status().rx_audio_timing_muted);
    } else if (drop) {
        zassert_equal(atomic_get(&reject_speaker), 0);
        // New real decodes may increase the maximum when this test runs alone.
        zassert_true(result.decode_max_us <= MAX(baseline.decode_max_us, 20000u));
    }
}

ZTEST(fusion_mode, test_received_voice_reaches_speaker) {
    if (!IS_ENABLED(CONFIG_HT_AMBE_CODEC_TEST_PROVIDER)) {
        ztest_test_skip();
        return;
    }
    receive_voice();
}

ZTEST(fusion_mode, test_rx_speaker_drop_does_not_fake_codec_timing) {
    if (!IS_ENABLED(CONFIG_HT_AMBE_CODEC_TEST_PROVIDER)) {
        ztest_test_skip();
        return;
    }
    receive_voice(false, true);
}

ZTEST(fusion_mode, test_rx_slow_decode_reports_muted_audio_until_restart) {
    if (!IS_ENABLED(CONFIG_HT_AMBE_CODEC_TEST_PROVIDER)) {
        ztest_test_skip();
        return;
    }
    receive_voice(true);
}

ZTEST(fusion_mode, test_tone_source_finishes_without_release) {
    FusionSettings settings;
    settings.source = FusionSource::Tone;
    zassert_ok(fusion_prepare_transmit(route(true), settings));
    zassert_ok(fusion_begin_transmit());
    wait_phase(FusionPhase::Finished);
    fusion::Demodulator demodulator;
    fusion::Frame frame;
    fusion::Voice voice;
    fusion::Metadata metadata;
    unsigned frames = 0, terminators = 0;
    k_mutex_lock(&io_mutex, K_FOREVER);
    for (size_t i = 0; i < radio_count; i += 2) {
        if (demodulator.sample(radio_samples[i], frame) && fusion::decode(frame, metadata, voice)) {
            if (metadata.kind == fusion::Kind::Communication) {
                zassert_equal(metadata.number, frames % 7);
                ++frames;
            }
            terminators += metadata.kind == fusion::Kind::Terminator;
        }
    }
    k_mutex_unlock(&io_mutex);
    zassert_equal(frames, 50);
    zassert_equal(terminators, 1);
}

ZTEST(fusion_mode, test_no_codec_keeps_metadata_and_rejects_microphone) {
    if (IS_ENABLED(CONFIG_HT_AMBE_CODEC_TEST_PROVIDER)) {
        ztest_test_skip();
        return;
    }
    zassert_equal(fusion_prepare_transmit(route(true, true), {}), -ENODEV);
    auto status = fusion_status();
    zassert_ok(status.error);
    zassert_false(status.codec_encode_available);
    zassert_false(status.codec_decode_available);
    zassert_equal(status.codec_error, -ENODEV);
    zassert_equal(fusion_begin_transmit(), -EINVAL);
    audio_cancel();
    fusion_cancel();

    modulator.reset();
    fusion::Frame frame;
    fusion::Voice voice;
    memset(frame.bytes, 0x77, sizeof(frame.bytes));
    append_frame(frame);
    zassert_true(fusion::encode(fusion::Kind::Header, "FT5D", "ALL", 0, 0, voice, frame));
    append_frame(frame);
    zassert_true(fusion::encode(fusion::Kind::Communication, "FT5D", "ALL", 0, 0, voice, frame));
    append_frame(frame);
    memset(frame.bytes, 0x77, sizeof(frame.bytes));
    append_frame(frame);
    zassert_ok(fusion_receive(route(false), {})); // RX audio requested, but only metadata available.
    k_mutex_lock(&io_mutex, K_FOREVER);
    input_position = 0;
    feed_rx = true;
    k_mutex_unlock(&io_mutex);
    for (unsigned i = 0; i < 150 && fusion_status().frames < 2; ++i) {
        k_sleep(K_MSEC(10));
    }
    status = fusion_status();
    zassert_true(status.frames >= 2);
    zassert_equal(strcmp(status.callsign, "FT5D"), 0);
    zassert_ok(status.error);
    zassert_equal(status.codec_error, -ENODEV);
    zassert_equal(status.decode_max_us, 0);
    k_mutex_lock(&io_mutex, K_FOREVER);
    const auto nonzero = speaker_nonzero;
    k_mutex_unlock(&io_mutex);
    zassert_equal(nonzero, 0);
}

ZTEST(fusion_mode, test_z_transport_fault_latches_and_cancel_cannot_clear_it) {
    zassert_ok(fusion_receive(route(false), {}));
    k_mutex_lock(&io_mutex, K_FOREVER);
    drop_capture = true;
    k_mutex_unlock(&io_mutex);
    wait_phase(FusionPhase::Fault);
    const auto failed = fusion_status();
    zassert_equal(failed.error, -ETIMEDOUT);
    fusion_cancel();
    zassert_equal(fusion_status().error, failed.error);
    zassert_equal(fusion_receive({1}, {}), failed.error);
}

ZTEST_SUITE(fusion_mode, nullptr, setup, before, after, nullptr);
