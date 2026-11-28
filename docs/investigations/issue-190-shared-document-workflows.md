# Issue #190: shared document workflow design

Status: proposed, 28 November 2026. This is a design and migration plan, not an
implemented ownership change. Source baseline:
`cde1cbd3f92c25ec260bc38f2ebda59996063efc` (`origin/main`).
[Issue #190](https://github.com/davelopware/scpefe/issues/190) remains the parent
scope. Proposed implementation tickets are in
[the issue drafts](issue-190-implementation-issues.md).

## Recommendation and scope

Add a native C++ `DocumentWorkflow` module to `libscpefe`. It owns every durable
document transition and composes generic target and private-record primitives.
Expose a separately versioned, typed request/completion interface through the C
ABI. Windows main-process and Android native drivers execute requested OS
mechanics and return facts. They never choose recovery, candidate settlement,
lease, success, retry, or journal policy. The WebView receives presentation
snapshots, safe errors, and decision requests only.

Keep the existing low-level container interface available to embedders. Reuse its
format, cryptography, rights checks, candidate construction, and transition
validation internally; do not recreate those policies in the new module.
Migrate supported clients by complete workflow families, with exactly one owner
of the active document. Do not route one native candidate through both old and
new orchestrators.

The inventory below includes currently unsupported Android actions. Their
shared implementation belongs in #190; enabling their UI and destination
mechanics is an explicit migration slice, not a claim about today's Android
feature set. Production KDF tuning and independent format review remain
separate gates ([#27](https://github.com/davelopware/scpefe/issues/27),
[#28](https://github.com/davelopware/scpefe/issues/28)).

## Evidence and action inventory

The tables audit source call sites and the decisions around them. Source keys
link to the exact baseline in the appendix. Tests were read, not executed for
this documentation change. “Move” below means proposed final ownership.

| Action / transition | Windows today | Android today | Final shared decision; remaining OS mechanism |
| --- | --- | --- | --- |
| Select an existing target; create destination; cancel; persist reference | `CreationTargetFlow`, lifecycle host picker handlers, opaque target recognition [W1], [W2], [W3] | `ScpefePlugin` picker callbacks; `AndroidDocumentTargets.registerPicked`, persisted grants and UUID-to-URI map [A1], [A2] | Shared generation, protection, adoption and reference-retention policy; host picker, grant prompts and opaque reference registry. Picker cancellation is an input, never implicit close. |
| Create container; publish initial bytes; abandon created target | `DocumentService.createDocument`, `abandonCreatedDocument`, `#atomicWrite`, witness adoption [W3] | `create` journals `writePendingCreate` before provider publication; `removeCreated` refuses unguarded delete [A2], [A3], [A4] | Shared baseline, exact candidate journal, verification, adoption and conditional cleanup. Host reserves a destination, writes bytes and reports compare/delete support; never deletes changed/uncertain data. |
| Open, framing validation, password unlock, content adoption | `openDocument`, `#openActiveContainer`, pending bootstrap and recovery-base fallbacks [W3], [W4] | `open`, `unlock`, retained encrypted image and native context [A3] | Shared authenticate/adopt order; host exact reads. Shared UI still presents password entry. No provider metadata is an authenticated head. |
| Reread; identity, head witness, rollback, replacement and divergence | `#observeHead`, `revalidateTargetForReplacement`, `acceptHeadMismatch`; `HeadWitnessStore` graph comparison [W3], [W5] | Controller exact-image comparison and recovery base/hash checks; `AndroidHeadWitnesses` exists separately with tests, but is not used by controller [A3], [A5] | Shared authenticated document/head comparison, acceptance tokens and witness advancement. Host reads/writes opaque private bytes. Wire Android witnessing through the shared path. |
| Stage replacement; save/discard/cancel before switch or exit; claim invitation | `ReplacementCoordinator`, `switch-document`, `close-document`, host protection and generation [W2], [W6] | Plugin invalidates generation at pickers/lock/close; controller closes prior native ownership during admission [A1], [A3] | Shared protected adoption and user-decision token tied to observed state; host external-open delivery, window-close mechanics and picker presentation. |
| Automatic eligible-editor entry; lease acquisition, active holder attention | `#acquireLease`, `#leaseAcquisition`, native lease advice [W3], [N2]; frontend `adoptAuthenticated` requests entry [F1] | Controller `enterEdit`, frontend automatic entry [A3], [F1] | Shared attempts once after authentication; returns read-only plus structured attention if blocked. Frontend stops owning the decision to attempt/acquire. |
| Lease heartbeat, stale evidence, takeover and cancellation | `#refreshLease`, `#issueLeaseTakeoverToken`, generation checks, native candidate publication [W3] | `refreshLeaseIfDue`, plugin five-second scheduler; no exposed takeover command [A1], [A3] | Shared deadlines, monotonic evidence, reauthentication, single-use takeover consent, exact observed lease, and fail-to-lock policy. Host supplies time and schedules due-event calls. |
| Exit edit mode; lock, unlock, suspension, resumption, release; locked close | `lock`, `#finishLock`, suspended lease map and release candidates; secure-lock coordinator [W3], [W7] | `lockNow`, `unlock`, `closeNow`, `releaseLease`; plugin screen-off, pause/resume/destroy [A1], [A3] | Shared checkpoint, retained lease, stop refresh, resume/reacquire, guarded release and cleanup. Host detects screen-off/activity and clears visible secrets promptly. Backgrounding checkpoints without closing dialogs. |
| Inactivity; debounce/continuous checkpoint and regular-save scheduling | `DocumentService` timers plus lifecycle host inactivity timer [W2], [W3] | Plugin inactivity constant; controller due checks; each working update checkpoints [A1], [A3] | Shared settings validation and all deadlines. Host timers wake the module; elapsed time never grants permission independently. |
| Edit, cursor, checkpoint, scope/revision rotation, delayed acknowledgement | `updateWorkingCopy`, `#flushActive`, journal queue; shared `WorkingCopy` creates/rotates scopes [W3], [F2] | `updateWorkingCopy`, force checkpoint, native submit, scope/revision checks, manual-save reset [A3] | Shared native accepted content version, checkpoint obligation, scope adoption/retirement and stale result rejection. Frontend owns immediate editing/undo/search and projects acknowledged durable status. |
| Manual save; regular provisional save; provisional discard | `saveDocument`, `regularSaveDocument`, `#discardProvisional`, preserve newer edit version [W3] | `save(manual)`, `regularSaveIfDue`, pending exact bytes and newer checkpoint handling [A3] | Shared seal/provisional distinction, candidate preparation, durable journal, publication, rebase of newer edits and baseline projection. Never infer clean from adapter return alone. |
| Candidate prepare/settle; conditional publication; readback | `CandidatePublication` and `PublicationService` path/opaque implementations [W4], [W8] | Controller plus `TargetPublication.publish/verify` [A3], [A6] | Shared one unresolved candidate, exact-byte identity, ordering, definite/ambiguous classification, native acknowledgement and retry decision. OS adapter only guarded mutation and physical staging/flush. |
| Recovery discovery; authenticate, restore, retain or discard unreadable/unsaved work | `WorkJournalStore` discovery/bootstrap; `restoreRecoveredWork`, discard variants and protected mismatch handling [W3], [W9] | `AndroidWorkJournals.recover`, unresolved count, `restoreRecovered`; bridge has unsupported discard commands [A3], [A4], [F3] | Shared discovery counts, authenticated binding, stale-base protection, explicit discard, restore eligibility and lease acquisition. Do not apply a journal to replacement document bytes. |
| Pending publication, conflict, retry, crash/restart, cleanup | `#openPendingDocument`, reconnect/discard, `PublicationService.resume`, tracked sibling/recovery-base files [W3], [W4] | `reconnectPending`, `pendingSaveOperationId`, journal survives controller destruction [A3], [A4] | Shared exact candidate recovery even without in-memory operation ID; classify target candidate/base/other/missing/unavailable, preserve ambiguity; cleanup only proved redundant artifacts. |
| Divergence assessment, merge, changed rights, missing ancestor | `beginDivergenceResolution`, `saveDivergenceResolution`, ancestor and current-right checks [W3], [N2] | Bridge commands currently unsupported [F3] | Shared authenticate related replicas, permissions/lease recheck and one merge candidate. UI supplies the user's resolution; adapters do no graph policy. |
| Own password change, invitation create/claim/cancel, identity reconciliation, slot permissions/removal | `changePassword`, `createInvitation`, `claimInvitation`, `reconcileIdentity`, `#publishSlotAdministration` [W3] | Bridge currently unsupported; low-level native library has slot candidates [F3], [N2] | Shared policy plus publication/reopen credentials, rotation, recovery preservation and witness adoption. No credentials in adapter diagnostics. |
| Backup: eligibility, UTC name/collision, attempt, exact replica, outcome | `backupDocument`, `suggestedBackupTarget`, `ActivityEventWorkflow`, `publishReplica` [W3], [W4], [W10] | Bridge unsupported [F3] | Shared clean sealed requirement, attempt publication before action, naming suggestions/collision policy, byte verification and pending outcome. Host destination picker or exclusive reservation and actual bytes. |
| Plaintext export: confirmation, conversion, protected-target aliases, attempt/outcome | `exportPlaintext`, `assertDistinctPlaintextTarget`, `publishPlaintext`, activity workflow [W3], [W4], [W10] | Bridge unsupported [F3] | Shared explicit authorization, bytes, attempt-before-action, protected-target policy, interrupted-action confirmation and outcome journal. Host reports alias facts and executes write. Unknown alias safety fails closed. |
| Compaction, verified pre-rewrite backup, invariants | `compactDocument`, `#performCompaction`, `#verifyCompaction` [W3] | Bridge unsupported [F3] | Shared administrative/clean/lease/confirmation checks, exact backup and candidate postconditions; host backup destination mechanics. |
| Profile/settings, head witnesses, slot hints and private quotas | Windows profile/settings atomic writes and witness MAC key/store [W3], [W5] | `AndroidProfileSettings`, `PrivateStateFiles`, witness store, target grants [A2], [A5], [A7] | Shared validation and document-affecting configuration, witness/hint meaning and quotas; adapter private directory mechanics and grant registry. Slot-hint persistence/use is not evidenced in current revised-v3 unlock; add/validate it deliberately, do not claim it exists [N3]. |
| History/activity viewing; diagnostics and future format migration | Native copied graph/history; no direct target action in history queries [W3], [N2] | Native/JNI reads; diagnostic/native smoke separate [N2] | Existing native graph authority; no extra primitive for views. Future released-format migration must use same backup/publication workflow. No new v1/v2 format reader is part of #190. |

### Raw storage call audit and exceptions

| Call family / owner | Audited locations and disposition |
| --- | --- |
| Windows document reads/create/delete | `DocumentService.#readTarget/#createTarget/#removeCreatedTarget`, `#atomicWrite`; move behind target primitives. Profile/settings `readFile/mkdir/open/writeFile/sync/rename/link/unlink` move behind private-record primitives [W3]. |
| Windows publication filesystem mechanics | `PublicationService`: recovery base and transaction reads; exclusive open/write/sync/close; rename/link; readback; cleanup unlink; realpath/stat/lstat alias facts; create-only backup collision attempts. Retain mechanics in path adapter, move ordering/reconciliation/cleanup authority into shared protocol [W4]. |
| Windows opaque-target calls | `document-target.mjs` and opaque branches of `PublicationService` call adapter read/publish/create/removeCreated. Replace the four all-true capability flags with actual guarantee levels [W1], [W4]. |
| Windows private records | `WorkJournalStore`: readdir/read, JSON and AES-GCM, bootstrap, temporary write/sync/rename, unlink. `HeadWitnessStore`: key create/read and authenticated store replacement. Move schemas, encryption/MAC and decisions into native module; host stores bytes [W5], [W9]. |
| Windows activity bypasses | `ActivityEventWorkflow` directly reads source at lines 128 and 290 and external target at 245. All must cross the new target primitive; migrating only `DocumentService.#readTarget` would miss them [W10]. |
| Android provider calls | `AndroidDocumentTargets`: `ContentResolver` stream reads, persisted permission/query facts, `openFileDescriptor("rwt")` writes, target map commit and grant release. Keep these mechanics; remove high-level `TargetPublication` classification and controller ordering [A2], [A6]. |
| Android private records | `PrivateStateFiles`: bounded read, quota/free-space checks, temporary file, descriptor sync and atomic move; `AndroidWorkJournals`: crypto/schema/discovery and delete; `AndroidHeadWitnesses`: comparison/MAC/key/store; profile/settings records. Keep physical byte I/O and OS capacity facts, move semantic validation and recovery decisions [A4], [A5], [A7]. |
| Native / shared frontend | `Container` retains a candidate and trusts explicit publication outcomes; it does no target I/O. `WorkingCopy` owns editor state and transport scope creation; `DocumentSession` coordinates presentation. Remove durable transition authority from frontend while retaining local UI state and validation [N1], [N2], [F1], [F2]. |
| Explicit OS-only exceptions | Windows `main.mjs` instance acknowledgement files, single-instance routing, window/preload loading and clipboard are shell mechanics, not document recovery state. Android grant mapping, screen receiver, lifecycle dispatch, worker scheduling and APK assets remain host mechanisms. They cannot classify document success. Profile UI drafts are presentation; validated values consumed by document transitions are shared policy. |

The audit covers direct target/private I/O in current production Windows
modules and Android controller/provider/private modules, including source
directories reused by the WebView Gradle build. Re-run the storage-call search
when each slice lands and at final closeout; this baseline inventory cannot
certify future call sites.

## Seam comparison

| Plausible seam | Depth and locality | Compatibility / execution cost | Decision |
| --- | --- | --- | --- |
| Portable TypeScript workflow in a privileged shared runtime | Reuses Windows async I/O, but Android needs a new native-side JS runtime or puts authority in the WebView; native and JS still share candidate policy. | Large Android runtime/composition change; v1 core retained. | Reject for this scope: durable/security authority must be outside the WebView. |
| Native coordinator with synchronous host function callbacks | Small direct interface; real Windows and Android adapters; decisions and protocol tests local to C++. | Java can block its serial worker, but current Windows asynchronous `fs` cannot safely become synchronous callbacks from C++ worker execution. Requires moving all Windows physical I/O into native code or blocking a privileged JS thread. | Viable alternative if later measurement justifies a native Windows storage adapter. Not the initial migration. |
| Native coordinator returning typed effects and accepting typed completions | Native module owns continuation/state; host is a mechanical dispatcher. Both existing async Windows I/O and serial Android calls fit. Crash protocol and decision tests cross one seam. | Additional request IDs/lifetime rules; no JS callbacks across a C++ worker. Separate additive workflow symbols preserve low-level embedding. | Recommend. One outstanding effect limits interface and cancellation complexity. |

This is a deep module if deleting it would force journal, lease, publication,
recovery, and lifecycle decisions back into both hosts. An effect driver with
branches such as “retry save” or “clear journal after success” fails that test:
those branches belong inside `DocumentWorkflow`. A raw `SaveDocument` callback
would merely rename today's duplicate workflow.

## Typed primitive interface

The following is contract notation, not a public header or final spelling.
Requests and completions use tagged native types, explicit lengths and bounded
owned byte buffers; no JSON document semantics cross the storage seam.

```text
TargetRef = opaque host-owned stable bytes (never interpreted as a path)
RecordKey = { namespace, opaque key }  // shared module supplies bounded keys
EffectId  = { workflow generation, monotonically increasing request number }

Effect =
  DescribeTarget(TargetRef)
  | ReadTarget(TargetRef, byteLimit)
  | MutateTarget(TargetRef, Mutation, Precondition, operationToken)
  | CompareTargets(TargetRef, TargetRef)
  | ReadPrivate(RecordKey, byteLimit)
  | ExchangePrivate(RecordKey, expectedVersion, Replace(bytes) | Remove)
  | ScanPrivate(namespace, cursor, itemLimit)

Mutation = WriteExact(bytes) | Remove
Precondition = ExactBytes(bytes) | Absent | ReservedEmpty(reservationToken)

Completion = { EffectId, typed result | PrimitiveFailure }
PrimitiveFailure = {
  cause: unavailable | missing | permission_denied | no_space | quota |
         unsupported | precondition_changed | cancelled | io | integrity,
  mutation: not_attempted | definitely_unchanged | may_have_changed,
  retry: potentially_transient | user_action_required | unsupported
}
```

One target read also serves readback: a separate “verify” adapter method would
duplicate comparison policy. `DescribeTarget` reports maximum sizes, readable /
writable / fresh-read availability, write atomicity (`atomic_replace` or
`in_place`), guard strength (`atomic_compare` or `check_before_write`), flush
guarantees, exclusive-create / conditional-remove support, and a capability
epoch. With an operation token it also enumerates that operation's tracked
staging artifacts as opaque target references; those use the same read and
conditional-remove primitives. Mutation completions report created artifact
references, and restart descriptions recover them without deriving paths in
shared code. `CompareTargets` returns same / distinct / unknown plus an optional
opaque physical-identity witness valid only for its stated epoch; it does not
decide export eligibility. A new target selection/reservation is an OS input
delivered to the workflow with capabilities, not an adapter-owned creation
workflow. Destination naming suggestions and collision retry decisions are
shared. OS pickers may return actual display names separately.

Clock readings (`monotonic_ms`, `utc_ms`, boot identity) and lifecycle/user
events enter as typed workflow inputs. The module returns its next deadline.
Production randomness remains in native crypto. Grant acquisition/release is a
host operation requested after shared target-retention decisions; retained
references must survive process restart. No path, URI, clock value or provider
revision token proves a document's identity or freshness.

### Ordering, ownership and execution

1. The privileged host submits a command/event with the current generation.
   The native module validates it, runs pure/native work, and either returns a
   result/attention or one effect. Driver dispatch is exhaustive by effect tag.
2. Only the matching completion can advance that effect. Reject duplicate,
   forged and out-of-generation IDs. No reentrant workflow calls during native
   execution; no host callback retains a borrowed pointer. Effect bytes remain
   owned by the native effect until completion or explicit release.
3. The driver executes at most one effect for the workflow at a time. Expensive
   native work uses the host worker, never the UI thread. There are no hidden
   native worker threads or event loops. A bounded input queue accepts urgent
   lock/close invalidation while expensive work completes.
4. Lock-start hides frontend plaintext immediately. Invalidate command adoption,
   then drain the last accepted edit/checkpoint obligation and attempt the
   mandatory encrypted checkpoint. A failed checkpoint cannot prevent lock.
   Completion reports the stronger checkpoint warning when applicable.
5. Cancellation before a mutation is `not_attempted`. Cancellation, timeout,
   worker loss, or lost completion after a mutation may have started is
   `may_have_changed`. Still collect storage evidence into the old transaction;
   a stale completion must never adopt content into a newer session. Canceling
   a UI request cannot erase a durable publication obligation.
6. Native command results carry generation, operation ID and accepted content
   version. Frontend projected state, late regular-save notices and warnings
   validate those fields. The host does not manufacture a success snapshot.

### Target guarantees and weaker providers

`ReadTarget` returns one complete bounded byte image or a typed error; no cached
image substituted by the application. An OS/provider can still expose stale
replica bytes. Exact comparison proves the observed image only, not cloud-wide
currency or resistance to a concurrent writer.

`MutateTarget` compares the requested precondition immediately before mutation.
An adapter claiming `atomic_compare` must prove comparison and mutation are one
indivisible storage operation. Ordinary read-then-rename and SAF stream writes
must advertise `check_before_write`; neither provides cross-process compare and
swap. Existing advisory editing leases remain advisory. The shared module may
use check-before-write as the specification already permits, but must preserve
the exact candidate and base, reread immediately, detect observable races, and
never describe the operation as exclusive publication. Unsupported guards are
explicit; the adapter cannot silently discard the precondition.

The primitive reports physical write facts, never “document saved.” File
adapters own same-filesystem staging, descriptor flush, replacement and required
directory/metadata flush. Provider adapters report flush/atomicity uncertainty
honestly; current `AndroidDocumentTargets.replace` writes and flushes a stream,
and supplies no proof of stable remote persistence [A2]. A matching readback is
required for every publication regardless of the reported write outcome.

`Absent` uses exclusive creation. `ReservedEmpty` requires both a host-owned
reservation from the just-completed creation action and an exact empty-image
guard; a selected pre-existing empty document is not automatically disposable.
Backups never overwrite an existing replica. Android guidance describes
`ACTION_CREATE_DOCUMENT` collision handling, but its reference also allows an
existing returned document: therefore picker type alone cannot certify an
exclusive reservation. Validate the adapter's actual provider contract; if it
cannot prove create-only behavior, request another destination/provider and do
not start copying. See the official [guide][saf-guide] and [reference][saf-ref].

Conditional removal is optional. When unavailable, retain the created target
and report cleanup attention. Never replace it with a read-then-unconditional
delete. Temporary paths stay adapter-private; a durable operation token permits
restart discovery of only that client's tracked staging objects. Their exact
contents and redundancy must be reported before the shared module authorizes
cleanup. Legacy tracked paths need an explicit migration mechanism below.

`CompareTargets` must cover lexical, canonical, physical and provider aliases
that the host can establish. Export rejects same or unknown identity. Recheck
at the write and protect the source's pre-attempt identity too, because source
publication can replace an inode. If a provider cannot enforce that protection,
only a proven fresh distinct destination is eligible.

### Private-record durability and discovery

`ReadPrivate` distinguishes missing from unreadable/unavailable. It returns raw
bytes plus an opaque version usable only for conditional exchange.
`ExchangePrivate` performs compare-and-replace/remove with atomic old-or-new
visibility, complete flush of bytes and required namespace metadata, and no
success until the requested durability is established. A failed exchange must
say whether the old record definitely remains or the outcome is unknown.
Readback establishes visible bytes only; matching bytes do not prove durability
after a failed file or namespace flush. Before any target mutation, require a
successful idempotent exchange or explicit flush confirmation establishing the
exact encrypted candidate record's durability. Otherwise retain recovery state
and block target mutation, even when readback matches. Exchange is idempotent
through the operation/version token, including after restart. Namespace ownership is
exclusive to one client driver; unsupported inter-process guarantees must be
declared, not assumed from the UI's single-document rule.

The coordinator owns serialization, envelope encryption/MAC, version checks,
document/target binding, quota policy, and records for work journals, witnesses
and slot hints. Host supplies app-private byte storage, actual capacity facts,
backup exclusion and OS-specific key custody if required. Cryptographic keys
and decrypted records never enter WebView effects. A witness integrity key
needed before document unlock can be a private opaque record; preserve its
existing authentication design rather than using target keys as substitutes.
Validated profile/settings values are inputs produced by shared validation;
their storage uses the same primitive without expanding document policy.

`ScanPrivate` lists bounded opaque keys and envelope bytes/versions through
`ReadPrivate`; it does not decrypt or choose recoveries. Public bootstrap data
is an untrusted discovery hint. Authenticate the base/create candidate first,
derive the journal key, authenticate the record, then verify document, target,
candidate and operation binding. Do not expose sensitive target names or draft
text in discovery summaries.

Existing Windows and Android private writes flush the file and rename/move;
the inspected implementations do not explicitly flush directory metadata [W9],
[A7]. This proposal requires adapter evidence for the stronger crash/power-loss
contract; do not label those current implementations conformant without it.
Separate process-crash tests from actual stable-storage guarantees. If a
platform cannot implement a required private durability guarantee, fail the
capability gate before publication and retain the earlier record.

## Shared publication and recovery protocol

The same protocol wraps creation, manual/regular saves, lease changes, slot
changes, merge, compaction, and activity attempt/outcome candidates.

| Durable point | Shared module action and restart rule |
| --- | --- |
| D0: no candidate record | Authenticate target and current access; validate command and user consent. Candidate bytes are produced exactly once. Failure cannot report saved or clear prior work. |
| D1: candidate journal durable | Preserve base, exact candidate, operation purpose, actor, accepted/submitted content version, newer edits, and any activity state. If exchange is uncertain, readback establishes visibility only. Require successful idempotent exchange or explicit flush confirmation of the exact record's durability before any target mutation; otherwise retain recovery and block. |
| D2: physical mutation attempted | Execute guarded write. On any uncertainty retain candidate and prior work. Never reencrypt a retry. A capability change or precondition failure requires a fresh shared decision. |
| D3: exact fresh readback | Candidate bytes: publication observed. Base bytes with definitely-unchanged mutation: definite refusal. Other bytes: authenticate, then conflict/replacement/rollback as applicable. Missing/unavailable/truncated/unreadable: preserve ambiguous recovery. Adapter status alone never decides. |
| D4: native candidate adopted | Acknowledge or resolve the retained native candidate exactly once; after restart rehydrate from authenticated exact bytes without expecting an old in-memory operation ID. Advance witness only from authenticated permitted observations. |
| D5: cleanup checkpoint durable | Rebase newer edits, preserve provisional unsaved state or pending external outcome, then conditionally replace/remove journal. A cleanup failure reports published-with-recovery-attention, never a fictional failed target write. Restart can repeat verification/cleanup without a second content revision. |
| D6: staging cleanup | Remove only proved redundant tracked staging/base objects and release unused references. Never remove another client's or potentially newer bytes. Cleanup failure retains tracking. |

Definite refusal and user intent are different: a manual save may remain
durably saved locally and pending even when the target write definitely did
not occur. A regular-save refusal preserves unsaved work and cannot imply a
manual seal. The coordinator records this distinction; primitive failure does
not decide it. A failed lease acquisition never grants edit mode.

Backup/export add a second durable obligation: publish attempt, journal
external-action-started, perform authorized external write once, read back,
journal observed result, publish outcome, clear only completed activity state.
Crash after action start but before known completion requires confirmation and
inspection, not automatic repetition. Backup copies the post-attempt exact
source bytes. Compaction requires a verified exact pre-rewrite backup before
preparing its rewrite. Rights and source identity are rechecked at the relevant
publication step.

### Authoritative state and frontend scope contract

`DocumentWorkflow` owns target/session generation, native handle, observed
encrypted image, authenticated identity/head/rights, witness attention, lease
session/evidence, candidate and transaction state, recovery attention, accepted
edit version, checkpoint obligation, durable baseline and deadline decisions.
It returns closed / locked / read-only / edit plus structured attention and
durable publication status. The module owns semantics of lock/close/replace;
the host owns delivery of OS facts and presentation clearing.

`WorkingCopy` retains immediate text, local undo/redo, selection and search.
Frontend dirty presentation may reflect local edits immediately, but cannot
authorize a host action or claim durability. Native returns the accepted
content version and manual-save baseline; native comparisons decide protected
close/backup eligibility. No duplicated durable “clean” boolean is writable
from React. Document-affecting automatic edit entry, recovery eligibility and
publication transitions move from frontend decisions to shared results.

Scopes identify editor transport generations, not durable document authority.
On adoption native issues a scope. Accepted revisions increase within it.
Successful publication seals only the submitted version; newer accepted edits
are rebased and remain unsaved. If no newer edits exist, native returns a fresh
scope and retires the old one atomically with its result. The next edit starts
at revision 1. Late updates/notices/warnings for retired scopes are rejected or
ignored. During migration a compatibility translator may accept a frontend
scope once at explicit adoption, then bind it in native state; it cannot let an
arbitrary new scope displace a protected journal. Retain PR #189's regression
sequence: first save → edit → second save → close → reopen → edit.

### Safe errors

Keep primitive cause, operation, mutation certainty, and recovery state typed
inside native code. Map them to stable public codes plus bounded structured
data. Preserve existing `LEASE_ACTIVE`, `LEASE_CHANGED`, `EDIT_DENIED`,
`STALE_OPERATION`, `TARGET_UNAVAILABLE`, `TARGET_CHANGED`,
`PRIVATE_STATE_UNAVAILABLE`, `RECOVERY_REQUIRED`, `PUBLICATION_PENDING`,
`PUBLICATION_FAILED`, `PUBLICATION_AMBIGUOUS`, `RECOVERY_CHECKPOINT_FAILED`,
`LOCK_CHECKPOINT_FAILED`, and specific merge/access reasons [F1], [F4].
Do not collapse a recognized lease failure into `OPERATION_FAILED` merely
because it crossed JNI/Capacitor. Unknown codes fall back safely. Native text,
paths, URIs, passwords, keys and clear content do not become error prose.
Lock-start carries the safe lease cause; lock-complete prefers the failed
checkpoint warning when present. Protocol tests assert both phase and cause.

## Versioning and existing private state

The current public `SCPEFE_ABI_VERSION` is **2**, while the clock table is named
`scpefe_host_services_v1` [N1]. “v1 client compatibility” in #190 includes that
table and existing container callers; it does not mean the current global
macro is 1.

Add `scpefe_workflow_*` entry points and separately versioned request/result
types with `struct_size`, contract version and explicit capability negotiation.
Freeze the existing table layout, symbols, status numeric values and old
context/container semantics. Follow the repository's global ABI negotiation
convention when adding the new capability; test previously compiled callers
and current source callers. Do not silently enlarge v1, redefine its version
field or require storage for a low-level context. Export-map and ABI fixture
tests must demonstrate coexistence. Internal C++ classes remain private;
adapters live in `_abi.cpp`, with documented declarations and purpose-named
class pairs.

Roll out native workflow ownership per fresh document session. An old host
session closes before adopting the new owner. Temporary compatibility shims
must dispatch both frontends to the same native workflow, not mirror its
decisions. Low-level embedder I/O remains an explicit supported path; supported
Windows and Android production composition must use the new path by closeout.

Existing journal envelope version 1 uses AES-256-GCM, a 12-byte nonce, a 16-byte
tag, and AAD `scpefe-work-journal-v1:<documentId>` on both platforms [W9], [A4].
Their payloads are **not interchangeable just because the envelope matches**:

| Existing state | Required migration treatment |
| --- | --- |
| Windows path publications with `transactionFile` / `baseFile` and stages | Import and authenticate exact candidate/base and prior work. Resolve legacy paths only in a restricted host importer that validates the recorded ownership, expected bytes and allowed target/staging relationships. Convert to an opaque operation token before further use; never treat decrypted arbitrary paths as deletion authority. |
| Windows `host-target`, activity, merge, provisional and credential changes | Preserve purpose, merge ancestor, `preserveWork`, external-action state and encrypted `reopenPassword`; verify exact native candidate identity/rights before retry. |
| Android pending creation | Accept authenticated `creation=true`, empty base, zero baseline sentinel and `bootstrap.createCandidate`; Windows validator/discovery currently expects a nonempty base, so blindly reusing it loses this case. |
| Android save payloads | Preserve `candidateText`, `targetHash`, `purpose="manual-save"` and newer draft text. Windows purpose allow-list differs; import with platform-tagged validation, not lossy field stripping. |
| Unsaved, conflict, unreadable, unknown version | Preserve exact raw bytes until authenticated migration or deliberate authenticated discard. No automatic “bad journal” deletion or reset to clean. |
| Witness records and integrity key | Preserve existing key and authenticated entries, comparison graph and target-hash mapping. Android's existing witness adapter must actually be wired into workflow adoption. A corrupt witness requires attention rather than silent trust reset. |
| Grant registry, profile/settings and slot hints | Keep target references stable; preserve grants while any journal uses them. Validate/import profile/settings schema without persisting secrets. Unknown hint is only a performance hint, never authorization. |

First ship native **readers** for the legacy variants and cross-language fixture
tests. Initially keep compatible writes where possible. Any new record version
needed for scope/transaction metadata is explicitly negotiated and written by
one owner. Migrate one document with atomic private exchange, retain the old
record until new encrypted bytes are durably reread/authenticated, and keep
restart-safe migration tracking. Never create two independently editable work
journals for one document. Unknown/newer record versions open read-only with
recovery attention; older app downgrade must refuse them safely. Container v3
bytes and document IDs do not change as a consequence of private migration.

## Acceptance and fault matrix

Each migration ticket takes the relevant rows below; final closure takes all
rows. Shared protocol tests use a deterministic primitive transcript and real
native container. Adapter tests run the same assertions against fault-injected
path and provider mechanics; happy-path shared tests alone cannot certify an
adapter. Hardware/provider integration evidence names its limits.

| Axis | Required cases and assertions |
| --- | --- |
| Every durable point D0–D6 | Success, refusal, error before/after effect, uncertain result, process kill immediately before/after acknowledgement, fresh-process restart. Exact candidate/base/prior work retained; no false save, duplicate revision, wrong cleanup or resurrected adoption. |
| Private storage | Short/partial write, full disk, quota/reserve refusal, missing directory, corrupt envelope, wrong key/AAD, unsupported version, rename/flush/remove failure and uncertain exchange. Inject matching readback after failed file or namespace flush: target mutation remains blocked until successful idempotent exchange or explicit flush confirmation proves durability. Previous recoverable record survives or unknown state blocks publication. |
| Target adapters | Local path and provider target; permission revoked/downgraded; missing/offline/stale reads; partial/truncated write; flush/replace/readback failure; capability epoch changes; claimed success with wrong bytes; write failure with candidate bytes present; races before/after precondition and readback. Matching bytes determine observed success only. |
| Identity/access | Same document descendant, rollback, divergence, unrelated document, removed slot, reduced rights, changed password wrapper, corrupt witness and first-observation client. Authenticating a journal does not bypass current target rights. |
| Scope/edits | Required first-save → edit → second-save → close → reopen → edit sequence on both clients. Newer edit while save/regular-save/checkpoint completes; old warning/notice after adoption; revision 1 in new scope; exact latest text recoverable after restart. |
| Lease/lifecycle | View-only/invitation denies; active/stale/clock-uncertain lease; confirmed recovery takeover; consent stale after reread; heartbeat lost; lock during native work or publication; screen-off, inactivity, pause/resume and locked close. Failures remain read-only/locked and keep actionable cause. |
| Recovery | Unsaved/provisional/pending/conflict/activity/creation/credential/merge legacy fixtures; unavailable target using authenticated bootstrap; incompatible base; restore/discard/keep; interrupted migration and cleanup; newer unsupported record. No destructive automatic retry. |
| Backup/export/compaction | Attempt publication prevents external action on failure; create-only collision; alias/unknown identity; post-attempt source change; interrupted action never repeated automatically; pending outcome survives; compaction requires verified backup and retains identity/metadata invariants. |
| Embedders / presentation | Old compiled C caller and current v1 clock table work without storage; shared results through N-API/JNI/preload/Capacitor/session retain exact known safe causes and suppress native text. Actual UI clears plaintext at lock-start before slow durable work. |

Existing useful regressions include Windows native document-service lifecycle,
lease candidate publication, activity, compaction, head witness and rendered
lifecycle tests; frontend scope/session tests; Android `PrivateStateInstrumentedTest`,
`DocumentTargetsInstrumentedTest` and `WebViewWorkflowInstrumentedTest` [T1].
Replace tests of removed platform policy with native protocol tests, while
retaining adapter and actual production-composition regressions. Do not retain
two authoritative implementations merely to keep old unit tests green.

No Node/Electron test/build was run for this plan. All later focused, retry,
integration and preview commands must follow
[resource safety](../agents/resource-safety.md). Before final #190 closure,
audit storage call sites again, update current ownership/specification docs to
the shipped implementation, verify no platform workflow exceptions remain
except the explicit OS mechanics above, and provide the validated Windows
preview from the exact final PR commit as required by the multi-issue runbook.

## Uncertainties to resolve in the first slice

- Demonstrate native effect buffers and worker dispatch in both N-API and JNI,
  including urgent invalidation without a synchronous JS callback.
- Demonstrate each private adapter's stable-storage contract, especially
  namespace flush and conditional exchange; current source alone is insufficient.
- Establish actual provider reservation/alias/guard capabilities. Unsupported
  backup/export safety must produce actionable attention, not optimistic success.
- Freeze bounded record sizes and legacy importer rules with fixtures, including
  Android creation and Windows credential/activity transactions.
- Decide the new exported contract version using actual old-caller compatibility
  evidence. No ABI number is allocated by this design note.

## Source appendix

All repository links below are pinned to the baseline; line anchors identify
the relevant declaration or start of the workflow, with the surrounding file
containing the related paths described above.

[W1]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/document-target.mjs#L1
[W2]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/document-lifecycle-host.mjs#L139
[W3]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/document-service.mjs#L246
[W4]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/publication.mjs#L291
[W5]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/head-witness.mjs#L125
[W6]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/replacement-coordinator.mjs#L5
[W7]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/secure-lock-coordinator.mjs#L15
[W8]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/candidate-publication.mjs#L8
[W9]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/work-journal.mjs#L204
[W10]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/activity-event.mjs#L128
[A1]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/android/web/android/app/src/main/java/org/scpefe/nativecore/ScpefePlugin.java#L37
[A2]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/android/native-smoke/app/src/main/java/org/scpefe/nativecore/AndroidDocumentTargets.java#L72
[A3]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/android/web/android/app/src/main/java/org/scpefe/nativecore/AndroidSessionController.java#L176
[A4]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/android/native-smoke/app/src/main/java/org/scpefe/nativecore/AndroidWorkJournals.java#L59
[A5]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/android/native-smoke/app/src/main/java/org/scpefe/nativecore/AndroidHeadWitnesses.java#L37
[A7]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/android/native-smoke/app/src/main/java/org/scpefe/nativecore/PrivateStateFiles.java#L60
[A6]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/android/native-smoke/app/src/main/java/org/scpefe/nativecore/TargetPublication.java#L27
[N1]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/include/scpefe/scpefe.h#L22
[N2]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/src/container/container.hpp#L104
[N3]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/src/container/revised_v3_container.cpp#L220
[F1]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/packages/frontend-core/src/document-session.ts#L602
[F2]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/packages/frontend-core/src/working-copy.ts#L157
[F3]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/android/web/src/bridge.ts#L142
[F4]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/windows/src/error-boundary.mjs#L39
[T1]: https://github.com/davelopware/scpefe/blob/cde1cbd3f92c25ec260bc38f2ebda59996063efc/apps/android/web/android/app/src/androidTest/java/org/scpefe/nativecore/WebViewWorkflowInstrumentedTest.java#L426
[saf-guide]: https://developer.android.com/training/data-storage/shared/documents-files
[saf-ref]: https://developer.android.com/reference/android/content/Intent#ACTION_CREATE_DOCUMENT
