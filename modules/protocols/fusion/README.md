# Portable Fusion DN proof of concept

The module handles V/D mode2 only:120-byte RF frames, FICH/Golay/convolution/CRC,
header/terminator callsigns, seven-frame DCH cycle and five raw49-bit AMBE2450
voice blocks per100ms communication frame. Group/direct transmission uses CS2,
FT6, editable source/destination and DG-ID0..99. FN6 auxiliary data is zero;
this implementation does not advertise a Yaesu model ID or implement GPS data.
RX accepts FT0..7 and extracts source/destination when their DCH CRC validates.

`fusion.hpp` is allocation-free, has no radio ownership and leaves outputs
unchanged on invalid FICH/input. DCH validity is independent of voice presence.
Voice triples protect only the first27 of49 bits; remaining22 bits are unprotected.
A corrected-triplet count is diagnostic, not proof of valid voice. FICH-CRC success
is required before exposing any received payload. Unsupported modes are rejected.

`fusion_modem.hpp` renders4800 samples at48kHz and consumes discriminator PCM at
24kHz. It uses beta0.2 RRC pulse shaping/matched filtering, sync gain/DC/polarity
estimation and Gardner timing correction. One owner preserves filter history
across frames. A frame filled with0x77 supplies100ms of startup preamble; the
caller determines actual preamble duration and owns RF, buffering and cancellation.
TX level is outer-symbol PCM amplitude, clamped to18000 to allow filter overshoot.
The samples still require hardware deviation calibration. RX sync is normalized
before output; callers must run the frame decoder. Each frame reacquires sync;
this does not provide a carrier detector or independently validate received RF.

`fusion_codec.hpp` wraps baocoder raw49-bit APIs, never DMR on-air framing.
`init()` allocates encoder/decoder once outside audio callbacks; reset/encode/decode
allocate nothing. Init can be retried after allocation failure; partial state is
released by the destructor. Do not copy or use one instance concurrently. PCM is
160 signed16-bit samples at8kHz per block. The wrapper selects unvoiced synthesis
quality1 (upstream default3) to reduce CPU work: the initial C62/FT-5D test
measured32,949us for one block and triggered the20ms guard. This changes decoded
audio approximation, not transmitted bits; target timing after this change must
still be measured. Invalid bit values and unsupported AMBE
tone/erasure frames return false; unsupported decoded frames are muted. Upstream
baocoder has one local functional patch: the encoder reconstructs each emitted
payload (including silence) for its prediction history, matching receiver gain
and spectral state. Copying the unquantised analyser state left gamma at zero
and caused excessive decoded gain on subsequent frames. The wrapper does not
change raw49 ordering. Other imported changes are trailing whitespace cleanup.
AMBE signalling tones remain unsupported. The fixed TX reference is a 200 Hz
harmonic-rich voiced signal, checked with an independent mbelib decoder; it is
not a DVSI signalling-tone frame or an over-the-air verification.

## Reference provenance

- Baocoder: https://github.com/jasiek/baocoder, commit
  `cef8125c7b2f3fffeecb8f2162a90d2bb0520ade`, ISC. Only codec source/header
  dependencies retained; crypto/tools omitted. Original `LICENSE` retained,
  including its notice about firmware-derived quantizer tables. No claim is made
  that this notice establishes independent redistribution rights to those tables.
- MMDVMHost: https://github.com/g4klx/MMDVMHost, commit
  `9384d683c9993f67af52b062b1bf9d4df11b6446`, GPL-2.0-or-later for imported code.
  YSFConvolution uses fixed arrays instead of heap storage and C rather than C++
  standard headers for the firmware toolchain. The unchanged Golay syndrome table
  comes from Golay24128.cpp; encoding/recovery surrounds it with bounded helpers.
  Frame layout follows YSFFICH.cpp/YSFPayload.cpp. Original licence retained.
- MMDVM: https://github.com/g4klx/MMDVM, commit
  `046e1df16105cbc33de3da7b7d6a03af402ed81d`, YSFTX.cpp defines the C4FM mapping
  and RRC beta0.2. Coefficients here are calculated from the analytic RRC formula
  at48/24kHz; physical deviation remains a bench setting.
- DroidStar: https://github.com/nostar/DroidStar, commit
  `becf1dede57c4a70a865e9cb4cac9247e505599a`, GPL-3.0-or-later,
  Copyright2019-2021 Doug McLain. Raw49-bit mapping and independent fixture
  generation use `ysf_scramble`, `generate_vch_vd2`, `writeVDMode2Data` from ysf.cpp.

## Checks and boundaries

Run `python3 tools/test_fusion.py` without network or external Python packages.
The committed nine-frame fixture is independently generated from pinned upstream
FICH/header and DroidStar voice/data code, not from this implementation. Regenerate
with `python3 tests/fusion/generate_reference.py` and matching upstream clones
under `build/fusion/{MMDVMHost,DroidStar}`. The harness suppresses unused upstream
logging declarations/JSON dependency; it does not alter upstream algorithms.

Native checks cover exact TX bytes and RX payloads, callsigns/DG-ID, invalid input,
correctable FICH/triple errors, rejected FICH and independent DCH-CRC failures,
30 modem channel scenarios (sample phase, +/-300ppm clocks, polarity, DC, gain,
noise), idle counter rebasing and50 codec tone blocks plus silence. Impaired modem
checks require identical recovered metadata/voice after FEC, allowing corrected
channel errors. `FUSION_SANITIZE=1` enables ASan+UBSan where available.

Native codec timing is not the Cortex-M33 timing budget. Each AMBE block has20ms
of real-time audio, and the worker also has modem and resampling work. Target
measurement/queue-underrun checks are required before claiming live voice works.
C62 builds emit `.su` stack reports; the codec has nested stack-heavy synthesis/
analysis functions, so size the dedicated worker from the complete call chain,
not the largest individual frame. Native object sizes are40bytes TX/732bytes RX;
codec states are additional initialization allocations, and TX output is9600bytes.
Do not put these buffers on a small audio callback stack. Keep audio callbacks
limited to bounded queue/ring operations; all codec/modem processing belongs to
the worker. FT-5D simplex framing works in initial bench tests; voice quality and C62
decoder timing still need improvement. Repeater testing remains deferred.

The local quality-1 synthesis patch replaces per-sample 64-bit division with
exact modulo-2^32 multiplication. PCM samples, phase and RNG state are unchanged;
a baseline regression covers qualities 1 through 64. This reduces CPU cost
without changing the RX timing guard or the decoder's audio model.

Codec integration uses the versioned interface described in
[the codec module guide](../../../docs/ambe-codec-module.md). The linked adapter
owns the only production baocoder type dependencies. Encoder/decoder structure
definitions were moved unchanged to the vendor-private `ambe_state.h` so the
adapter can initialize firmware-owned storage without vendor heap allocation.
