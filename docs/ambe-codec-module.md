# Optional codec image

Firmware contains the codec interface and loader, not an AMBE implementation.
A user-supplied image provides encode/decode through `include/ht/ambe_codec.h`.
Without a valid image, Fusion receives metadata and supports the preencoded
Development Tone; microphone PTT is rejected before RF and RX voice is unavailable.

## Install

In companion Firmware tools, connect the C62 bootloader, select a codec `.bin`,
review its compatibility and acknowledge the write. **Install codec** writes only
the codec region and verifies readback. Reboot to activate. There is no remove
operation. Ordinary firmware updates preserve the installed image; complete
flash backup/restore includes it. An interrupted installation can leave no valid
codec; reconnect and install again. The application and DSP are not replaced by
this operation. Install supporting firmware before using the codec image.

The file is unsigned trusted native code. Checks establish target/ABI compatibility
and integrity, not authenticity or a sandbox. Compatibility is independent of
firmware release numbers.

## Image format 1

C62 flash is 4 MiB mapped at `0x18000000`. Application occupies offset
`0x000000..0x0fffff`, DSP `0x100000..0x1fffff`, optional codec
`0x200000..0x2fffff`, storage/factory `0x300000..0x3fffff`.
The board partitions and firmware bundle tool enforce this separation. The pinned
SoC MPU maps the full 4 MiB flash as executable read-only memory. The codec runs
in place at `0x18200000`; it must contain all its runtime dependencies, no writable
globals, and no imports from the application or DSP.

All integers are little-endian u32. The 64-byte header is:

| Offset | Meaning | Required value |
|---|---|---|
| 0 | Magic, 8 bytes | `HTCODEC` followed by NUL |
| 8 | Image format | 1 |
| 12 | CPU/target ABI | `0x43363201`: C62 Cortex-M33 Thumb, AAPCS hard-float, fpv5-sp-d16 |
| 16 | Codec ABI | 1 |
| 20 | Total image bytes | At least 112, at most 1 MiB; exact local file length |
| 24 | Load address | `0x18200000` |
| 28 | API descriptor offset | 64 |
| 32 | CRC32/IEEE | Whole image, treating bytes 32–35 as zero |
| 36 | Reserved, 28 bytes | All zero |

The descriptor immediately follows: ABI version, struct size (48), capability
bits (encode=1/decode=2), sample rate (8000), samples (160), payload bits (49),
state bytes (1..65536), state alignment (power of two, at most 256), then four
32-bit pointers: init/reset/encode/decode. Init/reset are required; encode/decode
are required for their declared capabilities. Every nonzero function pointer
must be Thumb-tagged and point after the descriptor, within the image.

Companion checks this before erase; firmware repeats it at boot before making
the descriptor available. Boot accepts trailing slot bytes beyond the declared
image length; they are never part of the descriptor or valid entry-point range.
Missing/invalid image is an optional capability failure, not a boot fault.

## Runtime ownership

PCM is signed 16-bit mono, 160 samples at 8 kHz. Payload is 49 unpacked AMBE+2
2450 bits, each byte zero or one. Framing, gain, buffering, PTT/RF and the 20 ms
processing guard remain in the firmware. It owns the bounded aligned state
allocation. Callbacks initialize/reset that state, retain no caller pointers,
allocate nothing while processing and acquire no external resources. Only the
Fusion worker uses an instance. No application services are exposed to the image.

The immutable descriptor and code remain valid until reboot. Firmware validates
metadata before allocation/callbacks and clears output on errors. Unsupported
signalling frames remain silent. Native code is not hard-preempted if a callback
hangs; file checks do not establish execution time or semantic correctness.

Native tests use a synthetic transport-only provider, never a production codec.
CI also runs the absent-provider variants and shared header/parser rejection
checks. Physical image execution, timing and voice quality require radio tests.
