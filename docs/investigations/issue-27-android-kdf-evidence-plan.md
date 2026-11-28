# Issue #27: Android password-derivation evidence plan

Status: proposed measurement protocol, 28 November 2026. No benchmark has been
run and no production parameters have been selected by this investigation.
[#27](https://github.com/davelopware/scpefe/issues/27) remains a prerequisite for
[#28](https://github.com/davelopware/scpefe/issues/28).

Representative low-end supported Android hardware is required for acceptance.
No device availability or user hardware information is recorded in this plan.

## Current source baseline

At `cde1cbd3f92c25ec260bc38f2ebda59996063efc`, the unreleased
[container grammar](../format/password-container-v3.md) fixes KDF identifier 2,
Argon2id v1.3, operations 2, memory 67,108,864 bytes (64 MiB), 16-byte salt and
32-byte output. The [specification](../SPECIFICATION.md) treats approximately
one second per password attempt and 64 MiB as provisional pending hardware
testing and independent review. Do not silently lower costs on failure.

The [actual unlock loop](https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/src/container/revised_v3_container.cpp#L220)
currently tries physical wrapper order until successful authentication, with
one `crypto_pwhash` call per tried wrapper. Allocation failure maps to native
out-of-memory; current Android controller's general native-status translation
needs inspection in the benchmark to establish the final visible result.
Slot-hint optimization is not evidenced in this loop. Measure actual ordering
and call counts, including worst-case multi-slot failure, instead of assuming
each entire unlock costs one derivation. The canonical [domain model](../DOMAIN_MODEL.md)
describes slot hints and recovery-last ordering; record any implementation gap
separately from parameter tuning.

## Inputs still required

- A named representative low-end device and rationale against the supported
  Android/API/ABI floor, with Android version, RAM, SoC/ABI and access to run
  the real WebView app. No purchase or borrowing arrangement is assumed.
- Exact benchmark commit/APK hash, build variant, compiler/NDK/Libsodium versions,
  supported floor and release-performance comparability. Current WebView app
  ID is `org.scpefe.nativecore.smoke`; confirm from the measured APK.
- A test-only measurement/fault hook that records per-derivation start/end,
  physical attempt count and return status without secrets. No such completed
  benchmark harness or allocation-failure evidence is claimed here.
- Agreed responsiveness budget and memory-pressure procedure. Report the
  provisional one-second target separately from full multi-slot unlock latency.

## Reproducible collection protocol

1. Build/install the exact app once; archive APK SHA-256, source SHA, dependency
   versions, fixture hashes and command transcript. Use synthetic credentials
   and text. Any host Node/WebView build/test process follows
   [resource safety](../agents/resource-safety.md); no unconstrained retries.
2. Record device model/build/API/ABI, RAM/available memory, WebView provider and
   version, battery/charging/thermal state and power mode. Keep these constant
   or annotate each change. Keep the real production WebView visible and active.
3. Use 1, 8 and 9-slot fixtures with distinct synthetic passwords. Exercise
   first/middle/last ordinary slot, recovery/master slot, wrong password, repeat
   unlock, stale/missing hint behavior if implemented, and create/change-password
   derivations. Verify recovery remains last and hints cannot bypass authentication.
4. For each case collect 5 separately identified cold-process samples and at
   least 20 warm samples, serially with one derivation active. Record each raw
   duration and attempt count, then median/p95/max. Separate native KDF time,
   full native unlock, bridge latency and visible UI completion. Do not average
   first-slot and nine-attempt wrong-password costs together.
5. Measure UI heartbeat/input-to-feedback and frame stalls during derivation,
   app/native/WebView memory before/peak/after, GC, thermal throttling, low-memory
   events and process death. Repeat a named bounded pressure scenario and
   cooldown, not an uncontrolled whole-device OOM stress. UI remains interactive
   while native work runs; verify screen-off/lock cancels adoption of late output.
6. Demonstrate allocation failure deterministically at the actual KDF allocation
   seam in a test build, then exercise bounded real-device pressure separately.
   Verify no lower memory/operations retry, no false authentication success,
   no published weaker container, no corrupt private record and a reusable
   context after failure. Trace native out-of-memory through JNI and safe UI.
   A mocked generic error alone does not establish allocator behavior.
7. Reopen produced containers on Windows/native tooling and compare recorded
   header algorithm/cost values and identity. If candidate production parameters
   differ, document a deliberate pre-release format/vector change and rerun
   compatibility and measurement; do not bypass fixed-header reader validation.

Useful read-only collection commands (select the intended device first):

```sh
adb devices -l
adb -s DEVICE_SERIAL shell getprop ro.product.model
adb -s DEVICE_SERIAL shell getprop ro.build.fingerprint
adb -s DEVICE_SERIAL shell getprop ro.build.version.sdk
adb -s DEVICE_SERIAL shell getprop ro.product.cpu.abilist
adb -s DEVICE_SERIAL shell cat /proc/meminfo
adb -s DEVICE_SERIAL shell dumpsys webviewupdate
adb -s DEVICE_SERIAL shell dumpsys meminfo org.scpefe.nativecore.smoke
adb -s DEVICE_SERIAL shell dumpsys gfxinfo org.scpefe.nativecore.smoke
```

Android documents `dumpsys meminfo` and `gfxinfo` as diagnostic tools; they are
supporting snapshots, not proof of native allocation peaks or WebView input
latency. Instrument those in the harness as well.
[Android dumpsys documentation](https://developer.android.com/tools/dumpsys).

Libsodium documents explicit algorithm/cost inputs and a failure result when
computation cannot complete, usually due to refused allocation. Keep those
inputs fixed for the allocation-failure experiment and record the actual return
path. [Libsodium password hashing interface](https://doc.libsodium.org/password_hashing/default_phf).

## Evidence bundle and completion gate

Save the completed run under `docs/review/issue-27/` with a README identifying
the device/commit/APK, protocol, raw CSV/JSON samples, memory/frame traces,
sanitized failure logs, fixture manifest, reproduction commands and decision.
Suggested sample fields:
`device, build, webview, commit, apk_sha256, fixture_sha256, case, cold_or_warm,
sample, ops, memory_bytes, attempted_slots, kdf_ms, unlock_ms, ui_latency_ms,
peak_memory_bytes, native_status, pressure_scenario, thermal_state`.
No real password, document text or device serial belongs in committed evidence.

Close #27 only after representative low-end hardware evidence covers ordering,
responsiveness, memory and clean allocation failure, and the chosen identifiers
and exact costs have a reasoned recorded decision. Evidence from hardware outside that target class can validate the procedure
and expose issues, but cannot substitute for that acceptance criterion. Supply the resulting bundle and any unresolved limits
to independent review #28; #28 also retains its separate #24 dependency.
