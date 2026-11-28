# Issue #190: proposed implementation tickets

Status: unpublished drafts, 28 November 2026. These identifiers are planning
keys, not GitHub issue numbers. Design:
[shared document workflows](issue-190-shared-document-workflows.md).
No migration implementation or issue closure is implied by this document.

Publish in blocker-first order, attach as children of
[#190](https://github.com/davelopware/scpefe/issues/190), and replace planning
keys below with native GitHub blocking relationships or `Blocked by: #number`.
Use `enhancement` and the repository's five-role triage labels. Initially only
S1 can be `ready-for-agent` after design review; dependent tickets remain
`needs-triage` until their blockers close. Assign before implementation.
Use the [multi-issue runbook](../agents/multi-issue-runs.md): one integration
branch/draft PR and one active agent, with fresh implementation, independent
verification, merge, integration-test and publication stages per issue.

Keep production clients on their existing owner until a complete supported
workflow set is ready. Early slices exercise the new native path through test
and embedding composition. They must not alternate old/new ownership inside
one active document session. Each ticket's verification must include the
relevant rows of the design's D0–D6 matrix, with commands and limitations.

## S1 — Define the native workflow contract and prove both host drivers

Parent: #190. Blockers: none. Proposed initial triage: `ready-for-agent` after
review of the design and primitive semantics.

Add the separately versioned native workflow/effect seam and mechanical N-API
and JNI drivers. Prove request/completion ownership and adapter feasibility
before migrating document policy.

Acceptance:

- Typed target read/mutation/capabilities/alias and private read/exchange/scan
  contracts cover exact bytes, bounds, durability, weak guards, cancellation,
  safe errors and operation-token staging discovery/cleanup.
- Windows and Android execute a native-issued primitive and completion on
  their real worker composition without synchronous JavaScript callbacks or
  WebView authority. Duplicate/stale/reentrant completion and buffer lifetime
  tests fail safely; urgent lock invalidation cannot adopt a stale result.
- Demonstrate actual path/provider capabilities and private namespace-flush /
  exchange behavior, documenting unsupported guarantees honestly. Unsupported
  required durability blocks publication. Provider create-only/alias limits
  have explicit results; no invented atomic compare-and-swap.
- Existing v1 clock table, status values and previously compiled low-level C
  caller still work without storage. Export and source compatibility tests
  cover the new separately negotiated capability. Header comments comply.

## S2 — Share private-record schemas and preserve legacy recovery

Parent: #190. Blocked by: S1. Proposed initial triage: `needs-triage`.

Move work-journal, witness and document-affecting configuration validation and
crypto into native code over raw private-record primitives. Implement bounded
legacy readers before new record writes.

Acceptance:

- Fixtures from Windows and Android decrypt/validate through native code:
  unsaved, path/host-target, creation with empty base, manual/regular save,
  newer draft, conflict/merge, credential reopen, activity and witness records.
- Preserve exact candidate/base and all recovery fields; no lossy reuse of the
  Windows purpose allow-list for Android records. Bootstrap is untrusted until
  native authentication and identity/target checks finish.
- Interrupted migration/exchange/removal, quota/full disk, wrong AAD/key,
  malformed and newer-version records preserve prior data and attention.
  Downgrades refuse unknown versions safely; one editable journal per document.
- Restricted legacy staging importer validates tracked path ownership and
  exact bytes before converting to opaque references; arbitrary paths cannot
  authorize cleanup. Existing witness key/entries and grant references survive.

## S3 — Share exact candidate publication and restart reconciliation

Parent: #190. Blocked by: S2. Proposed initial triage: `needs-triage`.

Implement the native D0–D6 protocol around real container candidates. Replace
platform success/retry/cleanup decisions in the new composition with effects.

Acceptance:

- Journal exact candidate and base durably before writes; read back all bytes
  before adoption. Classify candidate/base/other/missing/unavailable images,
  preserving manual pending versus regular unsaved intent.
- Inject refusal, crash and lost completion around every durable step through
  both adapters; restart rehydrates candidates without old native operation
  IDs. Matching readback after reported write failure can succeed; claimed
  success with different bytes cannot succeed. Retrying never reencrypts.
- Unknown private exchange blocks target mutation; target uncertainty retains
  recovery; post-publication cleanup failure reports published plus attention.
  No duplicate revision, untracked cleanup or deletion of changed target data.
- Both path staging and provider in-place mechanics satisfy their declared
  capabilities. Exact readback never claims remote freshness or mutual exclusion.

## S4 — Share admission, freshness, recovery and replacement decisions

Parent: #190. Blocked by: S3. Proposed initial triage: `needs-triage`.

Implement create/open/unlock admission, authenticated head witnessing,
recovery discovery/restore/discard and staged replacement in `DocumentWorkflow`.

Acceptance:

- Both adapters exercise initial creation, failed create cleanup, opening and
  unavailable-target bootstrap. Android creation recovery is discoverable.
- Wire Android head witnessing into real admission. Descendant/rollback/
  divergence/replacement, corrupt witness and incompatible journal bases yield
  the same native attention and protected read-only result on both hosts.
- Save/discard/keep/cancel and replacement consent bind to generation and
  observed identity. Stale consent/results cannot close or adopt another session.
- Restoring/discarding recovery requires authenticated eligibility and explicit
  decisions; no journal applied to a replacement document, and unreadable work
  remains protected. Read-only admission composition passes on both clients.

## S5 — Share edit versions, leases, save and lifecycle policy

Parent: #190. Blocked by: S4. Proposed initial triage: `needs-triage`.

Move edit/checkpoint versions, manual/regular save, lease entry/refresh/takeover/
release and lock/close/deadline decisions into the native workflow. Adapt shared
frontend results while retaining immediate editor state there.

Acceptance:

- One native owner issues/adopts/retires scopes, seals submitted versions,
  preserves/rebases newer edits, and projects unsaved/provisional/pending states.
  First save → edit → second save → close → reopen → edit passes through both
  production frontend transports, including revision 1 in the fresh scope.
- Native performs eligible automatic edit entry, stale/active lease decisions,
  one-use confirmed takeover, current-right checks and due-event scheduling.
  Delayed heartbeat/checkpoint/save results cannot attach to another adoption.
- Screen-off, inactivity, background checkpoint, unlock/resume, locked close and
  exit use identical native policy. Mandatory lock clears visible plaintext at
  lock-start and continues despite final checkpoint failure; pause preserves dialogs.
- Real N-API/JNI → preload/Capacitor → frontend session tests retain actionable
  known safe lease/storage causes, suppress raw native text and prefer stronger
  checkpoint warnings. Unsupported advanced actions remain explicitly unavailable
  in new composition until S6; no fallback to the old owner mid-session.

## S6 — Share administration, divergence, backup, export and compaction

Parent: #190. Blocked by: S5. Proposed initial triage: `needs-triage`.

Migrate every remaining storage-using action, including Windows activity direct
filesystem reads, to the shared native workflow. Add Android host/destination
mechanics and presentation needed to expose the same actions safely.

Acceptance:

- Credential/identity/invitation/permission/removal and merge candidates retain
  current access checks, reauthentication, lease and ancestor requirements.
  Restart preserves changed-credential recovery without logging credentials.
- Backup/export publish attempt before external action, durably track action
  start/result, verify exact external bytes, retain pending outcome and never
  repeat an uncertain external action automatically. Backup is create-only,
  uses shared UTC naming suggestions and collision handling, and preserves ID.
- Export confirmation and alias protection cover source identity before/after
  attempt publication. Unknown provider safety refuses with actionable attention.
  Compaction requires confirmed eligible state and exact verified backup.
- Both hosts run the same transition paths, including UI/adapter tests for
  Android capabilities and refusal. No nominally enabled action routes to an
  old platform workflow or falsely promises an unsupported provider guarantee.

## S7 — Complete client cutover and certify the ownership audit

Parent: #190. Blocked by: S6. Proposed initial triage: `needs-triage`.

Switch supported production compositions to the complete native workflow and
remove duplicate platform decisions. Reconcile current architecture docs.

Acceptance:

- Repeat the action/storage audit against the final commit. Every row has one
  authoritative implementation; remaining host code is a mechanical driver,
  OS storage/picker/grant/lifecycle adapter or presentation. No unexplained
  raw document/private I/O bypass remains.
- Run the complete shared protocol/fault matrix and each adapter's applicable
  integration gates, legacy migration/restart fixtures, old embedder compatibility
  and actual frontend regressions. Node/Electron commands are serial and bounded
  per resource-safety instructions; record resource measurements.
- Update specification, library architecture and frontend ownership docs around
  shipped behavior, including safe errors, downgrade handling and provider limits.
- Final draft PR head equals the tested/pushed commit. Validated Windows preview
  workflow runs with tests enabled at that exact SHA; artifact link/expiry is
  recorded before ready-for-review. Parent #190 closes only with all actions and
  compatibility gates satisfied; post-merge cleanup preserves the preview.
