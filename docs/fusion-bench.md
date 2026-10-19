# Fusion DN simplex bench test

This branch adds a volatile **Development → Fusion DN test** mode. The first
independent peer is the Yaesu FT-5D. Automated framing, codec and simulated radio
checks do not establish over-the-air interoperability or target CPU throughput.
DMR work is shelved. Repeater operation, VW and WIRES-X are outside this test.

Use the matching firmware and companion packages from the local Fusion handoff.
Follow the normal backup/update procedure in the README; preserve the paired DSP
image. The existing codeplug format and stored FM/M17 channel modes are unchanged.

## Set up

1. Select a simplex channel on the C62, with identical RX/TX frequencies and the
   intended test power. Select the same frequency on the FT-5D and force **DN**
   rather than analog or wide voice. Start with DG-ID 00 on the FT-5D.
2. Open **Development → Fusion DN test**. Set the temporary callsign (default
   N0CALL), TX DG-ID 00 and RX filter All. This callsign does not replace the
   normal FM/M17 identity; the menu editor accepts up to nine characters.
3. Keep RX audio on initially. Select **Fusion: on**. This starts continuous
   discriminator reception and decoding; normal FM squelch does not gate samples.
   The RX LED indicates accepted decoded-frame activity, not analog carrier.
   Fusion is off at startup and leaving this submenu stops it.

## First pass: receive

Transmit a short DN voice message from the FT-5D. Note whether the C62 shows
its callsign/DG-ID, increasing Frames, and intelligible speaker audio. Record
Bad/CRC counts, Fixed triples, Codec error, Decode max and Codec overruns.

If audio fails, turn RX audio off and repeat. Metadata decoding remains active,
which separates modulation/framing results from the experimental voice codec.
The frame counter includes valid frames rejected by the optional DG-ID filter;
activity, source and speaker playback only follow accepted frames. CRC counters
refer to data, and Fixed triples to corrected voice repetition triplets; neither
is a measured voice BER. Unsupported AMBE signalling frames are muted.

## Second pass: transmit reference, then live voice

1. Choose **TX source: Tone** and hold physical PTT. The C62 sends a 200 ms
   preamble, header, up to five seconds of preencoded 200 Hz harmonic-rich
   voiced audio, and terminator.
   Report whether the FT-5D shows DN/callsign and produces a steady low buzz. This
   reference uses the corrected encoder offline. Independent mbelib decoding
   verifies stable voiced output and no clipping; FT-5D verification is pending.
2. Choose **TX source: Mic**, hold PTT and speak. **Mic gain** scales the speech
   samples before encoding, after DC removal. Start at the new 25% default
   (about -12 dB); 100% reproduces the previous input level. This is a test
   setting, not a calibrated microphone level. It does not affect Tone. Release to stop. Report FT-5D
   decoding/audio, Encode max, Codec error and Codec overruns. Each codec block
   represents 20 ms. An encoder taking longer than this ends live TX; slow RX
   decoding mutes audio while keeping frame decoding. The RX audio row then says
   **timing mute**; toggle Fusion off/on to restart. **Speaker drops** counts
   queue backpressure separately and never changes codec timing maxima or the
   codec-overrun count. Decoder synthesis now uses its lowest unvoiced quality
   setting to reduce CPU work; verify Decode max is below 20,000 us on the C62.
   Microphone TX is bounded to 60 seconds even when the ordinary transmit limit is disabled.
3. If the peer detects nothing, save an SDR IQ capture before changing settings.
   **TX deviation** (previously TX level) controls C4FM modulation amplitude,
   not speech volume or calibrated RF deviation. Lowering it too far can stop
   the peer decoding entirely. Keep the previously working setting while
   comparing microphone gain. Default 50%
   is amplitude 10000; polarity is adjustable. RX detects either polarity.

Physical PTT uses the existing 300 ms shared-pin qualification. Release requests
a bounded terminator/drain; Back exits through an independent cancellation path,
including while TX or a queued enable is pending. A held PTT after exit must be
released before normal voice TX can start. Power-off and faults also stop RF.
The companion provides ordinary menu keys and diagnostics, without remote PTT or
audio streaming. Settings are temporary and need reapplying after restart.

## Report

For each direction, record the build identity, frequency/power, source and DG-ID,
peer display, whether audio is silent/noisy/intelligible, and the diagnostic
counters and maximum codec times. FT-5D results and C62 timing remain pending
until this physical test is performed.

## Current audio follow-up

The F4 hardware test received audio briefly, then latched timing mute at
24,506 us with one codec overrun and no speaker drops. Both Tone and Mic were
reported distorted on the FT-5D. The next candidate removes software 64-bit
divisions from quality-1 unvoiced synthesis with bit-identical output. Host
timing improves; C62 timing must be measured again. The 20 ms guard remains.

The harmonic reference is deliberately buzzy rather than a pure sine. Compare
the FT-5D output with the independently decoded reference WAV supplied beside
the next packages. If the radio adds substantial distortion to that reference,
record the FT-5D speaker output for comparison. A separate mic gain control
does not explain or fix distortion of the preencoded Tone source.

## Optional codec build

The default build still includes the working codec. A build configured with
`CONFIG_HT_AMBE_CODEC_BUILTIN=n` supports metadata RX and preencoded Tone, but
shows **Codec: unavailable** and rejects microphone PTT without a transport
fault. This is preparation for a future binary codec installation workflow;
there is no additional codec file to select or flash yet.
