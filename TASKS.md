# KISS modem implementation

Approved scope: 1200-baud Bell 202 AFSK AX.25 on the current FM channel; serial KISS replaces companion traffic while enabled; disabled after reboot; physical PTT exits KISS, cancels queued/audio packet work and returns to voice. Switching channel/settings or exiting discards pending packets. Controller owns all RF. Standard KISS timing/persistence controls. Companion KISS client with raw/decoded packet display and APRS position/message composer (callsign/SSID, destination, path). No automatic beacons/retries. User performs client/hardware interoperability tests later.

No DSP replacement, additional modulation implementation, network service, automatic flashing, push or release publication in this scope. Existing 48 kHz audio and pinned DSP retained.

| ID | Status | Deliverable and acceptance | Dependencies / evidence |
|---|---|---|---|
| M1 | DONE | Bounded portable KISS + AX.25 HDLC/AFSK core. Known CRC/framing vectors, malformed/oversize recovery, independently generated RX signals and timing variations; no allocation in audio processing. | Native regression + GCC14 ASan/UBSan pass; review_kiss_core: no blockers, including zero-delay preamble fix. build/kiss/m1-core-tests.log. |
| M2 | DONE | Firmware serial ownership, packet queues/channel access, controller-owned TX/RX and physical PTT interruption; Modem menu/settings/status. Tests cover transitions, queue pressure, faults, cancellation and shared serial/PTT behavior. | M1; full gate build/kiss/m2-full-gate-fixed.log PASS; independent review cleared ListenTx fix. |
| M3 | DONE | Companion KISS connection and APRS composer, AX.25 decoding; explicit switching and exit, paired protocol definition/fixtures where needed. Tests cover encoding, malformed inputs and connection lifecycle. | M2; full gate build/kiss/m3-full-gate.log PASS, independent review_kiss_companion no blockers, native13 and paired/browser checks pass. |
| M4 | DONE | Full paired release gate, independent review, focused fixes, committed candidate, matching firmware/companion package and manual bench checklist. | Full gate m3-full-gate.log PASS; independent code/doc reviews clear. Paired archives built and identity/hash/ZIP verified in build/kiss/handoff; metadata refreshed after final commit. Manual guide docs/kiss-bench.md. Hardware/client verification pending user. |

Each milestone requires independent review before commit. Coordinator owns this board/state, integration, commits and final verification; workers do not delegate or commit. New worker per milestone. No external-client or RF test is claimed from automated checks.

## RX verification and client cleanup

User reported successful TX decode on another HT after enabling Ignore carrier; hardware RX remains pending. Preserve standard KISS and explicit sends; no status extension, DSP changes, automatic retries or publication in this follow-up.

| ID | Status | Deliverable and acceptance | Dependencies / evidence |
|---|---|---|---|
| M5 | DONE | Trace and verify PCM-to-KISS RX with known packets; radio shows busy-channel/TX-inhibited/queued/TX states; companion separates received/sent records, decodes supported APRS positions/messages, previews packets before explicit send, preserves drafts across reconnect, and clearly distinguishes serial connection from radio mode. Bounded malformed-input tests, review, full paired gate. | Full gate build/kiss/m5-full-gate.log PASS; independent review clear; synthetic RX14/14, menu19/19 and browser preview/invalidation checks pass. Hardware RX pending user. |
| M6 | DONE | Final matching local packages, metadata/checksum verification and updated RX bench steps. | M5; build/kiss/rx-handoff paired archives passed identity/hash/ZIP checks; m6-builds.log builds-only pass, full M5 test results reused. Final commit metadata refreshed before handoff. |

## Received APRS map

| ID | Status | Deliverable and acceptance | Dependencies / evidence |
|---|---|---|---|
| M7 | DONE | Interactive map of validated received APRS positions, latest position per callsign, bounded state, station details and packet-history focus. Locally bundled map library, optional online basemap with attribution, offline position list, safe malformed-input handling, root/subpath packaging, tests/browser QA/review/full gate. | Full gate build/kiss/m7-full-gate.log PASS; independent review_received_map clear; focused parser/UI/build/archive tests and browser QA pass (m7-focused.log, m7-browser-qa.txt). Standard KISS unchanged. |
| M8 | DONE | Verified matching local firmware/companion packages and final handoff. | build/kiss/map-handoff identity/hash/ZIP/source/vendor checks PASS; m8-builds.log builds-only metadata refresh, unchanged M7 test results reused. Final commit metadata refreshed before handoff. |

## Modem carrier LED

| ID | Status | Deliverable and acceptance | Dependencies / evidence |
|---|---|---|---|
| M9 | DONE | C62 RX LED follows KISS carrier/squelch state while packet capture stays continuous and speaker muted; clear on stop/TX/exit, preserve errors and voice/M17 behavior. Focused regression, independent C++ review, paired release gate and local handoff. | Full gate m9-full-gate.log PASS (C62 radio 30/30, 46 render comparisons); m9-led-open.log and m9-led-close.log fault checks PASS; independent review_modem_led clear. Matching package metadata refreshed after commit; no push/hardware actions. |


## Fusion DN / AMBE simplex proof of concept

Implementation approved 2026-10-18. FT-5D is the independent bench peer. Default
editable callsign N0CALL; TX DG-ID 00, RX accepts all by default with optional
filter. Development menu uses selected channel frequencies/power; physical PTT
holds TX and release stops it. Target live microphone AMBE encoding and speaker
decoding, with generated fixed test audio as an unverified reference until FT-5D
decodes it. Frame/metadata RX remains useful without working voice. No user
recordings required to begin. Repeater testing deferred; no claim of repeater
support. DMR tests/support stay shelved; no VW/WIRES-X, hardware mods or publishing.
Branch codex/fusion-dn from main 473461d, preserving other work branches.

| ID | Status | Deliverable and acceptance | Evidence |
|---|---|---|---|
| F1 | DONE | Portable DN framing/FEC/modulation/demodulation and pinned AMBE payload integration. Independent reference vectors, error/malformed-input checks and codec smoke/performance measurements; review before commit. | Full paired gate build/fusion/f1-full-gate.log PASS (46 render pairs), f1-sanitizers.log PASS, independent review_fusion_core clear after long-run timing fix. Target throughput/RF still pending. |
| F2 | DONE | Controller-owned audio/RF worker and Development UI/settings/statistics, bounded TX and independent PTT/fault/power shutdown, metadata fallback; focused integration tests and review. | Full gate build/fusion/f2-full-gate.log PASS, independent review_fusion_integration clear; radio51/C62radio32/Fusion6/UI21 pass,48 render pairs. Stack evidence f2-stack-usage.txt and visual UI checks pass. |
| F3 | DONE | Full paired checks, independent final review, verified firmware/companion packages and FT-5D simplex bench guide. Report physical interoperability as pending. | Full gate F2 reused for unchanged code; metadata builds f3-builds.log, paired packages build/fusion/handoff and f3-verify.log PASS. Independent handoff review clear, including embedded image hashes and license. Guide docs/fusion-bench.md; FT-5D bench pending. |

| F4 | DONE | Diagnose FT-5D static TX and silent RX; correct proven AMBE encoder prediction state, independently validate a voiced reference, distinguish decoder timing mute from speaker queue drops, and deliver reviewed/tested matching local packages. | Full gate f4-full-gate.log and final ASan/UBSan f4-final-sanitizers.log PASS; independent review clear (f4-review.txt). Independent codec/reference and quality benchmark evidence build/fusion/diagnosis. Paired packages audio-fix-handoff verified (f4-verify.log); C62 timing after quality reduction and FT-5D audio retest remain pending. |

| F5 | DONE | Follow up C62 RX 24506 us timing mute and distorted TX: exact synthesis fast path, separate microphone gain from modulation amplitude, focused regressions, independent review, full gate and matching local packages. Keep timing and RF guards; physical audio quality remains pending. | Full gate f5-full-gate.log PASS (48 render pairs); focused mode9/menu23 and exact synthesis regression PASS. Independent review f5-review.txt clear after bounded UI-help fix. Host synthesis benchmark 45.9% faster, bit-exact; C62 timing and FT-5D distortion remain pending. Local package destination audio-followup-handoff; final commit/identity verification recorded in state.md at handoff. |

## Fusion DN normal-mode integration — grill-me decisions

User confirms F5 hardware RX works and TX levels are good at25% microphone gain.
Deviation/audio calibration remains a later bench task. Normal-mode integration
was approved after the codec-boundary build passed on hardware.

Agreed scope: Fusion DN selectable in channels/VFO and companion; home label DN.
Support ordinary separate RX/TX frequencies and offsets like FM/M17, not a
simplex-only restriction. Check Fusion FICH/repeater handling against upstream;
physical repeater interoperability remains a bench acceptance item, with no
DMR slot timing requirement. Use global callsign, matching M17 behavior when
unset: RX allowed, TX rejected. Per-channel TX DG-ID00 and optional RX DG-ID
filter, defaultAll. Defaults Mic, RXaudioon, invertedTX, micgain25%; retain guards.
Keep development Tone/polarity/gain/deviation/diagnostics as temporary overrides;
normal mode returns to microphone after reboot. Saved global DN mic
gain/deviation settings; no channel-specific audio calibration. Paired companion
editing/validation/import/export; preserve existing FM/M17 data and settings.

| ID | Status | Deliverable and acceptance | Evidence |
|---|---|---|---|
| F6 | DONE | Integrate normal Fusion DN mode across radio/channel/VFO/persistence and companion; global callsign gate, split frequencies, per-channel DG-ID, global audio defaults and development overrides. Preserve RF ownership/PTT cancellation and existing channels. | Full paired gate f6-full-gate.log PASS (48 render pairs), f6-sanitizers.log PASS, independent review f6-review.txt clear after persistence/VFO-apply fixes. Legacy FM tone preservation and DN UI/storage regressions pass. Paired packages dn-mode-handoff verified in f6-verify.log; guide docs/fusion-bench.md. Physical repeater/deviation checks pending; no push/flash. |

## Codec boundary before normal-mode integration

User approved a codec-neutral boundary now, with baocoder still linked in. Binary
loader/flash slot/companion codec-file upload remain a separate future milestone.
F6 follows this preparatory step; no normal-mode integration in this milestone.

| ID | Status | Deliverable and acceptance | Evidence |
|---|---|---|---|
| F7 | DONE | Versioned C AMBE2450 descriptor and adapter with firmware-owned state; isolate vendor dependencies, retain bit-identical built-in audio, optional codec-free build. Metadata RX and reference Tone remain usable without codec; reject microphone TX before RF with clear UI. Validate ABI, memory/capabilities and unavailable behavior; independent review, full paired gate, commit and matching local packages. | Full gate f7-full-gate.log PASS (built-in/codec-free variants,48 render pairs), portable ABI and exact adapter equivalence PASS; independent f7-review.txt clear. Final sanitizer/package identities recorded in state.md at handoff. No loader or flash-layout changes. |

## Optional codec binary installation

Requested scope: install a user-selected codec image through companion firmware
 tools, using a documented target/ABI/integrity check before writing and again
before firmware activation. Approved: no bundled voice codec, local image installation with reboot activation,
no remove option or signatures. Keep checks limited to target/ABI, bounded layout
and CRC32; preserve installed image during normal updates.

| ID | Status | Deliverable and acceptance | Evidence |
|---|---|---|---|
| F8 | DONE | Define an optional codec image contract and verified flash region; companion preview/install and boot-time validation; preserve settings/DSP and installed codec during ordinary updates; safe metadata-only operation when absent or invalid. | Full paired gate f8-full-gate.log PASS (39 native suites, 48 render pairs); f8-sanitizers.log and companion rejection/preservation/readback tests PASS. Independent review clear. Final package identity verification recorded in state.md. Physical codec-image execution remains pending. No hot swapping or automatic downloads. |
