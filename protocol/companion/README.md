# Companion application protocol 1.9

This document and `contract.json` are the normative definition. `fixtures.json`
contains frozen examples used by both codecs. Generated constants belong to both
applications; regenerate with `python3 tools/companion_contract.py`, and check
freshness with `--check`. Any interface change updates this definition, both
implementations, fixtures and version together. Additive changes increment minor;
incompatible changes increment major. Both peers require exact major,
minor and release identity agreement.

Implemented scope: identification, session establishment, keepalive, close and
complete CPS transfer, live UI snapshots, ordinary virtual keys and remote PTT. Capability bit 0
(`CAP_CPS = 1`) advertises connected CPS when both settings and UI owners are
present; bit 1 (`CAP_UI_SNAPSHOT = 2`) advertises UI snapshots when the UI owner
is present; bit 2 (`CAP_UI_KEYS = 4`) advertises ordinary front keys and bit 3
(`CAP_PTT = 8`) advertises controller-owned remote PTT. `CAP_KISS = 16` advertises the explicit KISS handoff. Other bits are zero.
Protocol 1.0 is the public baseline; 1.1 extends its theme enumeration. Development-era protocol pairs and file
formats are unsupported; use firmware and companion from the same public release.
CSK bootloader traffic is a separate protocol and must never use this envelope.

## Automatic connection and physical PTT

Protocol 1.5 removes companion mode: UART and physical PTT remain enabled
without a menu toggle or unplug/Done confirmation. HELLO establishes a session
independently of RF state; individual operations retain their controller guards.

C62 recognizes physical PTT after the shared pin remains low for 300 ms.
Shorter pulses are treated as UART activity. A valid received byte proves a stop
bit occurred and resets the low timer, even when GPIO polling misses that high
level. Break/framing indications neither start nor reset the timer. A released
interval of 20 ms arms detection at startup; startup holds are consumed. Release
is immediate at the next controls sample. C62 briefly selects GPIO to read the
shared pad, then immediately restores UART RX. GPIO samples are deferred until
20 ms after valid serial input; queued UART bytes also defer the sample. The
UART peripheral and RX interrupts remain enabled. The GPIO settle wait is 1 us;
actual mux timing and serial burst-start overlap require bench verification.

CLOSE, expiry and UART errors revoke remote intent without suppressing physical
PTT. Physical PTT takes priority over remote PTT and cancels its hold; remote
expiry/release cannot stop physical TX or resume TX after physical release.
The C62 bench must verify mux sampling, UART reception and the actual cable. A continuous cable-driven low is electrically indistinguishable from a
PTT hold. UART reception stays enabled, but bytes cannot be received on a wire
physically held low; framing/session recovery follows release.

## Wire envelope

UART is 115200 baud, 8 data bits, no parity, one stop bit, no flow control.
Integers are unsigned little-endian. Encode the following bytes using COBS and
send `00 + COBS(raw) + 00`. Empty delimiters are ignored. No native structs are
sent. The raw frame is at most 216 bytes, its COBS body at most 217 bytes and the
complete wire frame at most 219 bytes, below the backend's 256-byte write limit.

| Offset | Bytes | Field |
| --- | --- | --- |
| 0 | 2 | Magic ASCII `HT` (`48 54`) |
| 2 | 1 | Protocol major, currently 1 |
| 3 | 1 | Protocol minor, currently 9 |
| 4 | 1 | Message ID |
| 5 | 1 | Flags: request 0, response 1; other values invalid |
| 6 | 2 | Payload length, 0..192 |
| 8 | 4 | Request ID; requests require 1..4294967295 |
| 12 | 8 | Session correlation nonce; zero before handshake |
| 20 | length | Payload |
| 20 + length | 4 | CRC-32/ISO-HDLC of preceding raw bytes |

CRC uses reflected polynomial `0xedb88320`, initial value `0xffffffff`, final
XOR `0xffffffff`; `123456789` gives `0xcbf43926`. Reject malformed COBS, magic,
length, flags or CRC without exposing partial payloads or replying. A partial
frame expires 500 ms after its first body byte. Oversize or expired input is
discarded through the next zero. Every outgoing frame has a leading zero so a
failed write's prefix cannot poison the next complete frame. UART errors reset
the parser and session. Physical PTT remains available during session recovery.

Responses use this pair's major/minor, echo message and request IDs and normally
echo session. The browser accepts only its outstanding request's response and
requires exact protocol versions for established sessions. During HELLO only,
it accepts a correlated bounded rejection from another protocol version to show
an immediate compatibility error, then closes without creating a session.
Short HELLO errors are handled before parsing extended identity/limits fields.
Unknown messages are never interpreted.

## Messages and payloads

IDs and status numbers are in `contract.json`. All replies start with one status
byte. Errors are exactly one byte; successful HELLO/CPS/UI replies have the layouts
specified below. Errors with malformed HELLO requests or protocol version mismatch also
use the short status reply.

**HELLO (1)** requires header session zero. Request payload is `release length:
u8`, that many printable ASCII bytes (`0x21..0x7e`, length 1..96), then `nonce:
u64`. The browser generates a fresh nonzero random nonce for every connection.
Reply payload for a well-formed version-matched HELLO is `status: u8`, `firmware
release length: u8`, release bytes, `target length: u8`, target ASCII bytes (1..8),
`capabilities: u32`, `max payload: u16`, `lease milliseconds: u16`. Targets are
`c62` or `emulator`. Limits are 192 and 1000; capability bit 0 is CPS and bit 1
is read-only UI snapshots, bit 2 is virtual front keys, bit 3 is remote PTT.

Release comparison is exact. On success the reply header session is the nonce,
the request ID establishes ordering and the lease starts. A release mismatch
returns the radio's required identity with MISMATCH and header session zero.
An identical retry of the last successful HELLO returns its cached reply without
extending its lease. A different well-formed HELLO replaces the current session;
a nonce equal to the most recently ended session is rejected with SESSION.
An expired session must reconnect with a fresh nonce. Nonces correlate messages;
this local serial connection provides no cryptographic authentication or replay
protection across reboot. Do not expose it as an authenticated network service.

**PING (2)** requires the active session and an empty payload. A new valid PING
extends the lease to 1000 ms from acceptance. An identical retry returns the
cached reply without extending the lease. The browser schedules a PING every
250 ms while idle; it permits only one outstanding request.

**CLOSE (3)** requires the active session and an empty payload. It returns OK and
immediately clears the session. Retransmitting CLOSE after closure returns
SESSION. Browser disconnect cancels serial streams and lets the radio lease
expire. Neither action changes physical PTT availability.

Non-HELLO requests require the active nonce and increasing request IDs. For the
last accepted ID, exactly matching message/payload returns the cached reply;
changed message/payload or older IDs return STALE. A new authenticated request
with invalid payload or unknown message consumes its ID and caches its error.
A protocol-version error or invalid session does not consume an ID. Reconnect
before the 32-bit request counter would wrap. The browser retries the identical
frame once after 250 ms and fails after a total of 500 ms. After session expiry
it must reconnect rather than replaying old mutations. New product requests that
return OK renew the lease; retries/errors do not. This permits paced multi-second
transfers without heartbeat interleaving. The browser suspends idle PINGs while
a transfer runs, waiting for any already outstanding PING before starting it.

| Status | Meaning |
| --- | --- |
| OK (0) | Accepted |
| INVALID (1) | Invalid payload or configured identity |
| MISMATCH (2) | Protocol or exact release mismatch |
| SESSION (3) | No active matching session, or reused last nonce |
| UNSUPPORTED (4) | Unknown message |
| STALE (5) | Old ID or changed contents for the last ID |
| BUSY (6) | Transfer/owner/local UI conflict or transient state change |
| FAILED (7) | RF/storage/other operation failure |
| PROTECTED (8) | Read-only protected settings store |
| CANCELLED (9) | Owner operation cancelled |

## Complete CPS transfer

The [CPS binary v5 definition](cps-binary.md) and `cps-fixtures.json` define the
complete payload. It is at most 41,371 bytes, including every bank containing
all 256 channels. The 192-byte frame limit stays unchanged; chunks carry at most
180 data bytes. Only one CPS transfer/baseline/result is retained per session.
All integers below are unsigned LE unless explicitly a status/flags byte.
Transfer tokens are the nonzero request IDs that begin the corresponding read
or write, scoped to the active session. A new request ID is used for each chunk
and status poll; retries must replay the exact frame. Cached chunk/COMMIT replies
do not advance a cursor or submit another settings operation.

| Message | Request payload | Successful response after status byte |
| --- | --- | --- |
| CPS_READ (16) | Empty | token:u32, RAM revision:u32, radio lifecycle:u32, radio config revision:u32, byte length:u32, complete CRC32:u32, storage generation:u32, flags:u8, save status:u8 |
| CPS_READ_CHUNK (17) | token:u32, offset:u32, count:u16 | token:u32, offset:u32, exactly count bytes |
| CPS_WRITE (18) | completed read token:u32, byte length:u32, complete CRC32:u32 | new write token:u32 |
| CPS_WRITE_CHUNK (19) | write token:u32, offset:u32, 1..180 bytes | No additional fields |
| CPS_COMMIT (20) | write token:u32 | write token:u32 |
| CPS_STATUS (21) | accepted write token:u32 | token:u32, state:u8, applied RAM revision:u32, storage generation:u32, operation status:u8, save status:u8 |
| CPS_CANCEL (22) | read/write token:u32 | No additional fields |

Read flags are bit 0 RAM data has a pending save, bit 1 store is protected;
other bits are invalid. Save/operation status bytes use the status table above,
never platform errno numbers. State IDs are ACCEPTED=1, APPLIED=2, DURABLE=3,
FAILED=4. In ACCEPTED, application is pending and applied revision is zero.
FAILED carries a nonzero operation status and zero applied revision. APPLIED
and DURABLE carry a positive applied revision and operation status OK. APPLIED
may carry a save failure or OK while waiting; DURABLE carries save status OK.

READ copies all applied settings and their RAM revision/status under one owner
lock. It also records stable controller lifecycle/configuration revisions,
rejecting a change across capture as BUSY. Chunks are read in strictly contiguous
offset order starting at zero, with positive count not exceeding the remaining
length. The last chunk creates a completed read baseline. Local editing during
read does not change the copied bytes/CRC or mix revisions. The reader validates
the complete CRC and binary codeplug before offering it for editing.

WRITE requires that completed baseline and rejects changes to RAM or controller
revisions as STALE. It consumes the baseline, creates a new token and stages the
replacement outside the applied database. Upload chunks use strictly contiguous
offsets starting at zero; wrong token/order is STALE, malformed/oversize chunks
are INVALID. An error never advances/overwrites the cursor. COMMIT requires all
declared bytes, matching complete CRC and fully valid binary/structural data.
CRC/decode or owner-submission failure discards the transaction. A rejected write
must start with a fresh complete read. Reading again replaces an old completed
read/finished result; an incomplete upload or still-pending accepted application
reports BUSY and must be cancelled/completed first.

COMMIT rejects open local editors/dialogs and pending local UI operations.
Owner-side validation covers every target configuration, stale RAM revision,
RX state and protected stores. The controller checks lifecycle/configuration
revision at execution. The complete RAM replacement publishes only after its
successful retained acknowledgement, preserving the maximum destination/import
ID counters. Ordinary UI keys report BUSY during this short accepted application
window; PTT/release/monitor/power/fault paths continue independently. Nothing
silently closes a local draft to permit a remote write.

An OK COMMIT means complete operation-slot acceptance. Poll STATUS with new
request IDs for application/durability, using a retained replacement result that
subsequent local operation IDs cannot overwrite. APPLIED data may have an
unsaved/failed store; visible storage publication may advance generation without
establishing durability. DURABLE means a successful complete owner save at/after
the applied revision; later ordinary local edits can be included in that save.
It does not claim the radio has remained unchanged since application.

CANCEL discards an incomplete read/completed baseline/upload, leaving applied
settings untouched. Accepted COMMITs return BUSY to cancellation and may settle
after cable loss or session expiry. Expiry, new HELLO, UART errors
discard all partial transfers/baselines; they do not undo a complete accepted
write or change physical PTT availability. A lost COMMIT/status reply therefore has uncertain
completion until a fresh read. The browser preserves its draft, offers export,
shows uncertainty and requires a fresh radio read before retrying. Before/after
JSON review and explicit confirmation precede each browser write.

## Read-only UI snapshots

The [UI snapshot schema 2 definition](ui-snapshot.md) and `ui-fixtures.json`
define the bounded presentation payload and transfer lifecycle. UI_POLL (32)
and UI_CHUNK (33) use the same exact paired session, ordering, retry and lease
rules. No UI navigation or RF command is permitted by this capability.

## Virtual front keys

Messages require `CAP_UI_KEYS`, the exact paired session and ordinary request
ordering/retry rules. Successful replies are exactly one OK status byte. An OK
press means copied FIFO acceptance, not proof of navigation or durable saving.
The radio owns all guards, drafts, wake/lock behavior and command execution.
Poll a fresh snapshot after acknowledgement; never predict the action locally.

| Message | Request |
| --- | --- |
| UI_KEY (34) | key:u8, pressed:u8 (0 release, 1 press) |
| UI_KEYS_CLEAR (35) | Empty |
| UI_KEYS_KEEP (36) | held mask:u32 |

Key IDs in `contract.json`: Up 0, Down 1, P1/Left 2, P2/Right 3, OK 4,
Back 5, Star 6, Hash 7, digits 0..9 are IDs 8..17, and PTT2/Quick is 18.
Quick opens the ordinary quick-controls menu; it is not an RF PTT command.
No literal text, RF PTT, power or quit command exists here. Unknown IDs/levels/mask bits/lengths
are INVALID. Digits use the radio's physical multi-tap/numeric behavior.

Physical and virtual ordinary presses enter one 16-entry copied UI FIFO in
successful enqueue order. A full FIFO returns BUSY without changing the held
state. One press per held key is accepted: another press without release is
INVALID. Neither firmware nor browser auto-repeats ordinary keys. Browser OS
repeat is ignored; repeated taps require releases. Producer uptime preserves
multi-tap timing. Existing shared drafts, Cancel/Save and wake-only first input
remain authoritative. Independent local RF/shutdown paths bypass this
queue.

Accepted presses start a separate 500 ms virtual-key lease. KEEP requires a
positive mask exactly matching the radio's held keys and renews it for 500 ms;
browser renewal is scheduled every 150 ms while held. Poll/PING/CPS never renew
this lease. A stale KEEP returns STALE and cannot reassert a held key. Release
is idempotent, bypasses FIFO capacity and clears its held bit/Star level; it
does not discard already accepted taps or extend their expiry. CLEAR bypasses
capacity, releases every remote key and invalidates unapplied remote presses.
Session replacement, close, lease expiry, UART error do the same.
Local entries survive all remote cancellation. After expiry no old press is
applied; a freshly accepted press establishes a new input generation. Generations
never wrap; exhaustion disables remote admission with STALE until reboot.

The UI owner independently expires remote Star before evaluating its one-second
lock gesture, even if the serial worker is stalled. A physical Star level cannot
be overwritten by virtual release, and matrix scanning cannot overwrite virtual
Star. Simultaneous physical and virtual Star cancels the combined lock gesture
until both release and a fresh press occurs. Other front presses and existing
PTT/fault/wake guards cancel it as before. Input dequeue is the owner acceptance
point; cancellation does not roll back an action already consumed by the owner.

The browser disables controls until a matching session and a snapshot younger
than 500 ms are available. Blur, leaving keypad focus, pointer cancellation,
hidden tabs, stale/paused display and foreground CPS work cancel virtual keys.
Cleanup requests wait for any current request/transfer; radio expiry remains
independent. Reconnect requires fresh input. Keyboard shortcuts are scoped to
the focused keypad, preserving typing in the offline codeplug editor.

## Remote PTT

`CAP_PTT` enables a separate controller-owned companion source. Physical PTT
remains available and takes priority over remote intent. Audio uses the radio microphone
and existing FM/M17 path; the browser sends no audio. All request/session/retry
rules above apply, including cached retries without renewal.

| Message | Request | Successful response after status |
| --- | --- | --- |
| PTT_PRESS (48) | Empty | press token:u32 (the PRESS request ID) |
| PTT_KEEP (49) | press token:u32, nonzero | None |
| PTT_RELEASE (50) | Empty | None |

PRESS accepts one hold only while powered and receiving, with valid TX
configuration, no TX inhibit and no fault. Busy controller/preparation/drain,
diagnostics, physical PTT intent, or an already held source returns BUSY; absent/old source session
returns STALE; invalid M17 callsign returns INVALID; power/fault/inhibit returns
FAILED. Acceptance is intent admission, not proof of RF keying. The sole radio
owner validates again and publishes actual TX/error in its normal presentation.
A successful PRESS interrupts local monitor and UI drafts/gestures using the
shared PTT activity observation. A held monitor cannot reactivate until released
and pressed again. Normal TX limits still require PTT release followed by a
fresh PRESS even when KEEP continues.

PRESS starts an independent 500 ms RF lease. A fresh KEEP with the exact press
token renews only that unexpired hold for 500 ms. Wrong token, old session,
released or expired holds return STALE; KEEP cannot reassert TX. Clients send KEEP
every 150 ms while held. PING, UI_KEY/KEEP, snapshots and CPS never renew RF.
Radio owner and preparation/drain checks observe expiry without serial-worker
or browser cleanup. Release bypasses ordinary queue/state-mutex capacity and is
idempotent within the active session. A normal M17 release may send its end
marker only within the remaining RF lease and normal transmit deadline; expiry
forces PA/audio stop without classifying expiry as a hardware fault. Session
replacement/close/UART error and power/fault shorten the deadline
immediately, including during termination. Existing hardware shutdown bounds
still apply; physical RF/audio timing requires the C62 acceptance bench.

The bundled web companion does not expose remote PTT or send PRESS, KEEP or
RELEASE requests. Its virtual keypad sends ordinary front-panel keys only.
The protocol retains these messages and the independent radio safety paths.

`ptt-fixtures.json` freezes payload shapes used by both sides. Native tests
exercise the actual independent radio intent and controller paths, including
expired/duplicate requests, queues, faults, power, limits and monitor arbitration.

## Pairing and checks

Development builds use `dev-` plus the first 32 hexadecimal characters of a
SHA-256 fingerprint of the shared source snapshot. Firmware and web builds must
be rebuilt after source changes. Tagged builds use `vX.Y.Z@<full Git commit>`
(optionally `-rc.N` on the tag), verify the tag identifies HEAD and require a
clean checkout. Target dependencies remain pinned by the existing build helper.
The archived-companion link extracts a validated version tag and uses the site's
configured hosting base path. Immutable archive assembly and deployment use
[release packaging](../../tools/release_packages.py) and the
[Pages workflow](../../.github/workflows/pages.yml).

Run `python3 tests/companion/check.py --node /path/to/node` for both codecs against
shared fixtures, recovery checks, C++ session semantics and mocked Web Serial
retry/unplug/reconnect behavior. Build both targets with `tools/build.py` and the
website with `companion/build.py`. The emulator backend currently has no serial
byte transport; these host checks exercise the actual codec/session core without
claiming electrical or on-radio timing validation.

## Protocol 1.1 theme extension

Protocol 1.1 adds Terminal Green, Terminal Amber and Terminal Ice as theme IDs
4, 5 and 6 in CPS and UI snapshots. Existing theme IDs and binary layouts are
unchanged; codeplug JSON, HTDB records and UI snapshots retain schema version 1.
The JSON theme names are `terminal-green`, `terminal-amber` and `terminal-ice`.
Both peers require protocol 1.1 and an exact release match before connected
operations. Older companions reject these new JSON names; use the matching
companion for import/export. Older firmware may fall back to Midnight when
loading a stored theme it does not know. Appearance uses four visible rows per
page, wrapping across all seven themes. The renderer derives the page from the
selected theme, so no extra presentation state or wire fields are needed.

When a protocol 1.0 radio returns a short protocol-mismatch response, the 1.1
companion may issue one 1.0 HELLO (with the normal single retry) using the
non-release identity `companion-identify`. This obtains the release identity for
the archived-companion link without establishing a session. Only a 1.0 mismatch
reply with session zero is accepted for discovery. The port is then closed;
connected operations still require the exact current protocol and release.

## Protocol 1.2 global FM CTCSS level

Protocol 1.2 adds the saved global FM CTCSS transmit level (0..127, default 74)
to complete CPS codeplugs. CPS uses binary v2, with a version 2 manifest ending
in the new byte; its maximum payload is 40596 bytes. Channels/banks retain
record version 1. JSON schema 1 accepts the optional `global.fm_ctcss_level`;
omission supplies 74 and exports include the field. Both codecs validate it.
Capabilities are unchanged: CPS still transfers the complete settings, and the
existing UI snapshot/key capabilities render and operate the generic menu item.
In protocol 1.2, both peers require protocol 1.2 and an exact release match before live UI or CPS
mutation. Older public stored manifests load with default 74, but downgrades
cannot read newly saved manifests. See [binary compatibility](cps-binary.md).

The bounded HELLO identity discovery described above also accepts known protocol
1.1 peers, using their reported minor version. The reply must match that version,
report a release mismatch and have session zero. Discovery provides the archived
companion link only; unknown protocol versions are rejected without a probe.

## Protocol 1.3 global LNA polarity

Protocol 1.3 adds `global.lna_inverted` (boolean, default false) and CPS binary v3.
The manifest appends one boolean after the CTCSS level; maximum payload is
40597 bytes. In protocol 1.3 both peers require protocol 1.3 and an exact release match before
live UI or CPS mutation. See [CPS binary compatibility](cps-binary.md) for compatibility.

## Protocol 1.6 menu and startup controls

Both peers require protocol 1.6 and an exact release match. UI snapshots use
schema 2 for the redesigned Appearance form, browser action/discard forms and
startup position. PTT2/Quick is ordinary key ID 18, including its held-mask bit.
It toggles Quick controls from Home and does nothing inside an editor. Firmware
owns temporary Monitor/Listen-on-TX overrides, drafts and all navigation.
CPS binary v4 adds `global.ui.startup_animation`; the maximum payload is 40598
bytes. See [UI encoding](ui-snapshot.md) and [CPS compatibility](cps-binary.md).


## Protocol 1.7 KISS handoff

`MODEM_ENTER` (0x40) requires `CAP_KISS`, an exact protocol/release match and
an established session. The request is empty; the response is one status byte.
OK means the controller actually enabled KISS on the current FM channel, with
no packet queued and no RF transmission. Invalid payload/non-FM mode returns
INVALID, unavailable controller/queue returns BUSY, stale channel/lifecycle
returns STALE, interruption returns CANCELLED and other errors return FAILED.
UI snapshots and CPS formats are unchanged.

Before entry the host drains its current transfer and clears virtual keys, then
stops heartbeat, UI polling, CPS and key traffic. This request is sent **once**,
never retried: an ACK can be lost after the radio switches parsers. The radio
waits up to 150 ms for retained controller completion using a cancellable entry
ticket, then sends the complete final companion response before switching the
serial parser. Timeout or a failed/short ACK invalidates the ticket and disables
KISS, including entry still queued while disabled. Controller rejection never
returns OK. Physical PTT, power/fault and configuration changes still take
priority; an OK reply does not promise that a later physical action has not
already exited KISS.

The browser uses a 1000 ms one-shot timeout. Only a confirmed OK transfers its
existing serial reader/writer to KISS, after a 50 ms guard. Error, timeout or
unknown outcome closes the port without resuming companion requests. Recovery
requires explicit radio menu selection and reconnect. KISS has no handshake or
ACK: direct connections assume the radio is already in KISS, and sending return
`C0 FF C0` is followed by port closure, not a success claim about radio state.
Normal discovery must establish a fresh companion session after exit.

Known protocol 1.0–1.6 HELLO layouts support the bounded identity-only discovery
probe for archived-companion links; mixed protocol/release sessions remain
rejected before mutation. See [KISS transport](../kiss/README.md).

## Protocol 1.8 Fusion test presentation

Home snapshots also accept `DN` for the volatile Fusion development test.
The shared menu and callsign editor carry its settings and diagnostics through
existing presentation fields and front-panel key events. This adds no persisted
channel mode, codeplug format change, remote PTT or browser audio transport.
Protocol 1.7 peers must upgrade to the matching firmware/companion pair.

## Protocol 1.9 Fusion DN channels

Fusion DN is a normal VFO/channel mode (`dn` in JSON, `DN` in presentation).
CPS binary v5 uses manifest v5/channel v2/bank v1 and raises the maximum payload
to 41,371 bytes. Per-channel DG-IDs and saved global Fusion audio controls are
paired with the firmware; [CPS compatibility](cps-binary.md) specifies defaults
and backward reading of existing FM/M17 records. Development controls remain
transient. Empty global callsigns allow reception but reject M17/Fusion voice TX.
Existing session/release matching and radio-owned navigation/PTT guards apply.

## Optional codec installation

Firmware tools accept codec image format 1 through the bootloader connection.
This is independent of the application wire protocol and its release handshake.
The image contract and flash region are specified in
[the codec image guide](../../docs/ambe-codec-module.md). A local image is checked
before erase, installed only in the codec slot and read back before success.
Normal firmware updates preserve that slot. Activation requires reboot.
