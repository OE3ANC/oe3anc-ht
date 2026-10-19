# AMBE codec module boundary

Fusion uses a versioned C interface in `include/ht/ambe_codec.h`. The default
provider remains linked into the firmware; there is no user-loadable binary,
flash slot, dynamic linker, or companion upload action in this milestone.

## Ownership and interface

The descriptor declares ABI version, descriptor size, encode/decode capabilities,
8 kHz signed 16-bit mono PCM (160 samples), 49 unpacked AMBE+2 2450 payload bits,
state size/alignment, and synchronous init/reset/encode/decode callbacks. Each
payload byte is zero or one; Fusion framing, FEC and modulation are outside the
codec. This raw codec interface can also serve another protocol's framing layer.

The firmware wrapper validates the descriptor before allocation or callbacks,
limits state to 64 KiB and alignment to a power of two at most 256 bytes, and owns
the allocation. The provider initializes that state and must acquire no external
resources, retain no input/output pointers, and allocate nothing in processing.
A single processing worker owns the instance. Reset clears stream history; the
provider descriptor must remain immutable and executable code must remain valid for the instance's
entire lifetime. Firmware owns gain, buffering, deadlines, PTT and RF control.

Status values across the interface are fixed int32 values, independent of OS
errno. The wrapper maps initialization failures to host errors and clears output
on failed calls. Unsupported AMBE tone/erasure frames remain silent. The codec
cannot key RF. The existing 20 ms processing guard remains unchanged.

`modules/codecs/ambe/builtin.c` is the only production adapter which uses
baocoder types. Its state combines encoder and decoder in host-owned memory;
the algorithms and quality-1 decoder setting are unchanged. Vendor regression
tests and generation tools may still call baocoder directly.

## Codec-free operation

`CONFIG_HT_AMBE_CODEC_BUILTIN=n` excludes the vendor code and makes the linked
provider return null. Fusion still decodes frame metadata and can transmit the
preencoded development Tone. Microphone TX is rejected before RF activation;
this is a capability limit, not a latched radio transport fault. The UI reports
that the codec is unavailable. A decode-only provider can receive voice, while
an encode-only provider can transmit it; neither implies the other capability.

The normal build retains the built-in provider. The full CI gate additionally
builds/runs Fusion worker and C62 backend tests with the codec excluded. Portable
checks cover descriptor rejection, capabilities, alignment, callback failures,
output clearing and exact adapter/vendor PCM and payload equivalence.

## Later binary installation

This is a native in-memory ABI, not a portable or validated file format. Pointer
width, architecture, endianness and calling convention must match. Native codec
code is trusted executable code; this interface provides no sandbox or hard
preemption of a stuck callback. Existing watchdog/processing checks still apply.

Before accepting user files, define and validate a flash slot against firmware,
DSP, settings and factory regions; establish the executable address, image
header/length, architecture and ABI checks, integrity/authenticity policy,
entry-point bounds and permitted dependencies. Define update preservation and
replacement behavior. Initialization must happen before voice use, with reboot
activation initially. None of those installation guarantees follow from merely
matching this descriptor. No firmware-specific services are passed through the
interface; any future standalone image must include its own required runtime
support and have its dependency closure checked during packaging.
