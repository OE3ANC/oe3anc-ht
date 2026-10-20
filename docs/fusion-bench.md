# Fusion DN operation and bench checks

Fusion DN is a normal channel/VFO mode with an optional installed voice codec. The user has
confirmed simplex RX/TX audio with a Yaesu FT-5D. Split frequencies are supported;
physical repeater operation and calibrated deviation still need bench testing.
VW, WIRES-X and DMR are outside this implementation.

Use the matching firmware and companion packages. Back up the codeplug before
updating. Existing FM/M17 records load with DN defaults; once saved, the new
record versions require this firmware or newer. Restore the backup when reverting
to older firmware. Preserve the paired DSP image during normal updates.

## Normal operation

1. Set the global callsign in **Radio** (or companion global settings). As with
   M17, an empty callsign permits reception but blocks transmission.
2. In VFO Settings or the channel editor, select **Fusion DN**. Set RX/TX
   frequencies, power and TX inhibit as for FM/M17. Start with simplex and force
   DN on the FT-5D. Home shows **DN**.
3. Set channel **TX DG-ID** (default 00), **RX filter** (default All), and **RX
   DG-ID** (default 00). The companion exposes the same fields.
4. **Radio → DN mic gain** defaults to 25%; **DN deviation** defaults to 50%.
   These are saved global controls. Mic gain scales speech before encoding;
   deviation scales modulation amplitude, not speech volume or calibrated RF
   deviation. Normal operation uses microphone, RX audio on and inverted TX.
5. Hold physical PTT to speak and release to stop. The normal transmit time limit
   applies. The RX LED indicates accepted decoded frames, not analog carrier;
   FM squelch does not gate digital samples.

Check both directions with the FT-5D, then verify DG-ID filtering and split
frequencies with an appropriate repeater. Current uplink FICH uses direct MR=0,
matching the pinned DroidStar transmitter; decoding does not reject repeater
MR flags. This framing inspection does not prove repeater interoperability.

## Development controls

**Development → Fusion DN test** remains a temporary override. It starts with
current channel/global values. Its callsign row displays the global callsign
and is read-only. Enable **Test override** to apply temporary Tone/Mic, RX audio,
DG-ID, polarity, gain and deviation controls. Back stops the override and returns
to the selected normal mode/settings; a held PTT must be released before another
transmission. Overrides are not saved. Power-off and fault shutdown remain
independent of the menu.

Tone sends a preencoded 200 Hz harmonic-rich voice reference for up to five
seconds. Microphone TX in the development override is limited to 60 seconds.
Normal DN does not have that additional development limit.

The diagnostic counters also show normal DN activity without enabling the
override. Record Frames, Bad/CRC, Fixed triples, Codec error, Encode/Decode max,
Codec overruns and Speaker drops when testing. The frame counter includes valid
frames rejected by the DG-ID filter; activity, source and audio follow accepted
frames. CRC counts refer to data; fixed triples are voice repetition corrections,
not voice BER. Unsupported AMBE signalling frames are muted.

Each codec block represents 20 ms. Slow encoding stops live TX; slow decoding
mutes audio while metadata continues. A timing mute is separate from speaker
queue drops. Restart reception to clear a timing mute. If a peer stops decoding,
record SDR IQ before changing deviation. The companion has menu controls and
codeplug editing, without browser audio streaming.

## Optional codec image

Firmware does not bundle an AMBE codec. Install a compatible local `.bin` using
companion Firmware tools and reboot. The tools preserve application/DSP/settings
and verify written bytes. Without a valid codec, metadata RX and Development Tone
remain available, while microphone PTT is blocked before RF.
See [codec installation and compatibility](ambe-codec-module.md).

After first installation, verify microphone TX and voice RX with the FT-5D and
check timing maxima. The previous linked-codec audio results do not by themselves
verify execution from an independently installed image.
