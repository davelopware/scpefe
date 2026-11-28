# Native storage contract feasibility (#192)

The additive interface is `include/scpefe/workflow.h`, negotiated independently
with global ABI 2 and workflow contract 1. The v1 clock table and existing
status values are unchanged; low-level container callers require no storage.
The S1 embedding probe issues DescribeTarget then bounded ReadTarget. It has no
document session, candidate, journal schema, adoption or publication policy.
Supported production clients retain their existing workflow owner in this slice.

The header defines all seven typed effects and their physical results. The
current N-API and JNI pumps marshal the two effects issued by the S1 probe;
future native continuations must extend those pumps before issuing another
effect. Unknown operations refuse explicitly. Both mechanical storage drivers
implement the seven physical operations independently of document policy.

Native owns copied command bytes and continuation state. Polling returns an
independently owned immutable effect; completion copies borrowed result bytes.
One outstanding effect is identified by generation and never-reused sequence.
Concurrent/reentrant calls refuse; atomic invalidation makes an old completion
or result ineligible for adoption, including during a bounded byte copy.
Destroy requires callers to drain, while copied effects survive their owner.
The read-only S1 probe can be abandoned. This does not authorize abandonment
of future durable mutation obligations.

Windows uses a real Node worker with asynchronous filesystem mechanics; Android
uses JNI on a serial executor, matching the native plugin's composition. No
synchronous native callback enters JavaScript or the WebView. Android lifecycle
threads may invalidate native ownership while a provider operation drains.
The host must hide frontend content at lock-start; actual document lock policy
and frontend cutover remain later slices.

## Storage guarantees and limits

Path target replacement is same-directory staging, file flush, immediate exact
read guard and rename. The guard is **check-before-write**, with a cross-process
race window. Absent uses an actual exclusive hard link. Reserved-empty and
conditional removal are unsupported. Hard links are detected as aliases;
unavailable identity is unknown. Operation-token staging names include the
client and target identity, survive driver restart, and are exposed only as
opaque references. A missing conditional-removal capability retains artifacts
for attention; it does not authorize an unconditional deletion.

SAF uses bounded real provider reads and immediate byte comparison before an
in-place stream write. Provider persistence remains unknown. Required stable
durability, create-only/reserved-empty and conditional removal refuse before
mutation. Equal provider references prove sameness; different provider URIs
remain unknown alias identity. A local emulator provider cannot prove cloud
provider freshness or durability.

Private records use an adapter-owned byte envelope containing only opaque
namespace/key, exchange token, tombstone and bytes. It is storage metadata,
not a document recovery schema. The namespace has one exclusive client driver;
cross-process compare/exchange is not claimed. Application composition must
enforce that ownership before enabling the driver. Reads are bounded, scans
return at most 256 keys and stop with quota attention after 4096 directory
entries. Native document quota/recovery policy belongs to the next slices.

Private exchange preserves atomic old-or-new visibility, checks the prior
opaque version, flushes exact bytes and establishes namespace durability before
success. Tombstones preserve versions across removal/recreation. The operation
token binds an idempotent retry to exact bytes/removal. A matching current
record is explicitly reflushed; readback alone cannot confirm durability.
An uncertain exchange retains raw records/staging and never becomes a durable
success. Later publication must require a successful durable private exchange.

POSIX paths and Android app-private storage flush the staged file, atomically
rename, then explicitly fsync the directory. Namespace creation also flushes
its parent. Unsupported filesystem operations fail explicitly. Android uses
`android.system.Os` directory descriptors, outside the WebView.

Local Windows NTFS uses the native helper: flush staged bytes, same-directory
`MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH)`, reopen the destination with
`FILE_FLAG_WRITE_THROUGH`, and `FlushFileBuffers`. The helper refuses nonlocal
or non-NTFS media. This relies on the documented OS storage contract:
[MoveFileExW](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-movefileexw),
[CreateFileW metadata flushing](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilew),
and [FlushFileBuffers](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-flushfilebuffers).
The OS calls establish the requested contract; tests do not certify physical
power-loss behavior of every device, filesystem or storage controller.

## Focused evidence

The relevant S1 matrix rows are ownership/buffer lifetime, stale/duplicate/
concurrent completion, urgent invalidation, bounded and missing target reads,
weak/exclusive guard facts, staging restart discovery, aliases, private version
exchange/removal, and visible readback after failed namespace flush. D0–D6
candidate crash/restart protocol and actual document UI adoption belong to the
subsequent migration slices; this probe makes no publication-success claim.

Local native workflow/export/context tests and the previously compiled old C
caller passed. The N-API worker/path/private fault suite passed 5/5, zero skips,
in a scope with MemoryHigh 768M, MemoryMax 1G, no swap and TasksMax 256:
0.87s, maximum RSS 146504 KiB, zero swaps. Initial contained configure/build:
15.36s, maximum RSS 231800 KiB, zero swaps.

Cross-platform acceptance additionally requires the Windows native helper and
Android JNI/provider/private instrumented tests in `android-native-smoke.yml`.
Their result and exact tested SHA must be recorded before this ticket closes.
No local Android SDK or emulator is available; a source/compile inspection is
not substitute evidence.

## Hosted Windows containment proposal (approval pending)

Repository resource policy requires systemd for Node/Electron test/build trees.
The Linux N-API proof and Windows native primitive tests alone do not establish
literal Windows N-API worker execution. Windows cannot provide a systemd scope.
The proposed alternative is prepared for review and **does not change policy**.
`windows_workflow_node_proof` defaults false; pushes never execute that Windows
Node job. Enabling its manual workflow input requires explicit approval.

`tools/windows_bounded_runner.cpp` creates a Job Object before starting the root
process suspended. It verifies configured limits, assigns the root before
resuming, allows no breakaway and includes descendants. A 1 GiB aggregate
private-commit limit and 256 active-process limit are enforced by Windows.
A guaranteed 768 MiB notification terminates the job; polling the recorded
peak also catches threshold crossings. Threads are sampled every 50 ms and
the job terminates above 256. Timeout, kill-on-close, final descendant drain
and JSON resource/exit evidence are mandatory; unsupported setup fails closed.

These limits differ from cgroups: Windows Job Objects do not disable swap or
report its count, private commit differs from resident memory, and the thread
cap is sampled rather than a hard kernel task limit. The runner reports these
limitations along with exact peak job commit, sampled RSS and thread count,
elapsed time, exit status and remaining process count. Its native self-tests
cover normal/nonzero exit, timeout, an orphan descendant, memory notification
and thread threshold without launching Node.

The prepared focused command is:

```powershell
scpefe_windows_bounded_runner.exe --timeout-ms 30000 -- node.exe --test --test-concurrency=1 ./apps/windows/test/workflow-worker-proof.mjs
```

The gated workflow separately contains addon configure/build under the same
runner, then runs this dependency-free proof; no bare test/build fallback is
provided. This does not authorize uncontained Windows previews.

Windows contracts used here: [job inheritance, accounting and notifications](https://learn.microsoft.com/en-us/windows/win32/procthread/job-objects),
[hard aggregate commit/process limits and kill-on-close](https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-jobobject_basic_limit_information),
[guaranteed memory notifications](https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-jobobject_notification_limit_information),
and [suspended process creation](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-createprocessw).

Independent-verification repairs add regressions for bounded scan retention,
typed Android LIMIT/INTEGRITY failures and cancellation during the final private
namespace flush. Scan results copy keys instead of retaining complete encrypted
envelopes. A cancellation observed after replacement or its idempotent reflush
returns CANCELLED with MAY_HAVE_CHANGED, retaining the exact visible record;
only a later successful durable retry can report the exchange complete.
