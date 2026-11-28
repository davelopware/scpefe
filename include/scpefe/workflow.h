#ifndef SCPEFE_WORKFLOW_H
#define SCPEFE_WORKFLOW_H

#include "scpefe.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SCPEFE_WORKFLOW_VERSION 1u
#define SCPEFE_WORKFLOW_MAX_BYTES (64u * 1024u * 1024u)
#define SCPEFE_WORKFLOW_MAX_REFERENCE 4096u
#define SCPEFE_WORKFLOW_MAX_TOKEN 64u
#define SCPEFE_WORKFLOW_MAX_SCAN_ITEMS 256u

/* Borrowed input bytes; copied before an API call returns. No implicit terminator. */
typedef struct scpefe_workflow_bytes { const uint8_t *data; size_t size; } scpefe_workflow_bytes;
/* Generation and never-reused sequence identify one native-issued effect. */
typedef struct scpefe_workflow_id { uint64_t generation; uint64_t sequence; } scpefe_workflow_id;
/* Exhaustive physical operations; no document policy belongs in their drivers. */
typedef enum scpefe_workflow_primitive {
    SCPEFE_EFFECT_DESCRIBE_TARGET = 1, SCPEFE_EFFECT_READ_TARGET = 2,
    SCPEFE_EFFECT_MUTATE_TARGET = 3, SCPEFE_EFFECT_COMPARE_TARGETS = 4,
    SCPEFE_EFFECT_READ_PRIVATE = 5, SCPEFE_EFFECT_EXCHANGE_PRIVATE = 6,
    SCPEFE_EFFECT_SCAN_PRIVATE = 7
} scpefe_workflow_primitive;
/* Minimum physical durability requested; visible readback never raises this level. */
typedef enum scpefe_workflow_durability {
    SCPEFE_DURABILITY_UNKNOWN = 0, SCPEFE_DURABILITY_BYTES = 1,
    SCPEFE_DURABILITY_NAMESPACE = 2
} scpefe_workflow_durability;
/* Guard guarantees, including the ordinary read-before-write race window. */
typedef enum scpefe_workflow_guard {
    SCPEFE_GUARD_UNSUPPORTED = 0, SCPEFE_GUARD_CHECK_BEFORE_WRITE = 1,
    SCPEFE_GUARD_ATOMIC_COMPARE = 2
} scpefe_workflow_guard;
/* Target replacement visibility, independent of guard and persistence. */
typedef enum scpefe_workflow_atomicity {
    SCPEFE_ATOMICITY_UNKNOWN = 0, SCPEFE_ATOMICITY_IN_PLACE = 1,
    SCPEFE_ATOMICITY_REPLACE = 2
} scpefe_workflow_atomicity;
/* Mutation preconditions must be enforced or explicitly refused. */
typedef enum scpefe_workflow_precondition {
    SCPEFE_PRECONDITION_EXACT = 1, SCPEFE_PRECONDITION_ABSENT = 2,
    SCPEFE_PRECONDITION_RESERVED_EMPTY = 3
} scpefe_workflow_precondition;
/* Replacement and conditional removal share the same certainty rules. */
typedef enum scpefe_workflow_mutation {
    SCPEFE_MUTATION_REPLACE = 1, SCPEFE_MUTATION_REMOVE = 2
} scpefe_workflow_mutation;
/* Safe physical causes; never include platform exception messages or target names. */
typedef enum scpefe_workflow_cause {
    SCPEFE_CAUSE_NONE = 0, SCPEFE_CAUSE_UNAVAILABLE = 1,
    SCPEFE_CAUSE_MISSING = 2, SCPEFE_CAUSE_PERMISSION = 3,
    SCPEFE_CAUSE_NO_SPACE = 4, SCPEFE_CAUSE_QUOTA = 5,
    SCPEFE_CAUSE_UNSUPPORTED = 6, SCPEFE_CAUSE_PRECONDITION_CHANGED = 7,
    SCPEFE_CAUSE_CANCELLED = 8, SCPEFE_CAUSE_IO = 9,
    SCPEFE_CAUSE_INTEGRITY = 10, SCPEFE_CAUSE_LIMIT = 11
} scpefe_workflow_cause;
/* Cancellation after a write could start must report MAY_HAVE_CHANGED. */
typedef enum scpefe_workflow_certainty {
    SCPEFE_MUTATION_NOT_ATTEMPTED = 0, SCPEFE_MUTATION_UNCHANGED = 1,
    SCPEFE_MUTATION_MAY_HAVE_CHANGED = 2
} scpefe_workflow_certainty;
/* Facts about retry mechanics; retry policy remains native. */
typedef enum scpefe_workflow_retry {
    SCPEFE_RETRY_TRANSIENT = 0, SCPEFE_RETRY_USER_ACTION = 1,
    SCPEFE_RETRY_UNSUPPORTED = 2
} scpefe_workflow_retry;
/* Alias facts never confer export authorization; unknown fails closed. */
typedef enum scpefe_workflow_alias {
    SCPEFE_ALIAS_UNKNOWN = 0, SCPEFE_ALIAS_SAME = 1, SCPEFE_ALIAS_DISTINCT = 2
} scpefe_workflow_alias;
/* Opaque namespace/key, each at most 256 bytes; no path semantics. */
typedef struct scpefe_workflow_record_key {
    scpefe_workflow_bytes name_space;
    scpefe_workflow_bytes key;
} scpefe_workflow_record_key;
/* Actual guarantees at an epoch, never inferred from picker type or readback. */
typedef struct scpefe_workflow_capabilities_v1 {
    uint32_t struct_size;
    uint64_t epoch;
    uint64_t max_bytes;
    uint32_t readable, writable, fresh_read;
    uint32_t atomicity, guard, durability;
    uint32_t exclusive_create, reserved_empty, conditional_remove;
} scpefe_workflow_capabilities_v1;
/* Discovers only this client's artifacts for the supplied durable operation token. */
typedef struct scpefe_workflow_describe_target {
    scpefe_workflow_bytes target, operation_token;
} scpefe_workflow_describe_target;
/* One complete uncached host observation, bounded during reading. */
typedef struct scpefe_workflow_read_target {
    scpefe_workflow_bytes target;
    uint64_t byte_limit;
} scpefe_workflow_read_target;
/* Exact bytes, immediate guard and epoch; no atomic compare is implied. */
typedef struct scpefe_workflow_mutate_target {
    scpefe_workflow_bytes target, expected, value, reservation_token, operation_token;
    uint64_t capability_epoch;
    uint32_t mutation, precondition, required_durability;
} scpefe_workflow_mutate_target;
/* Compares OS identities, including physical aliases where supported. */
typedef struct scpefe_workflow_compare_targets {
    scpefe_workflow_bytes left, right;
    uint64_t epoch;
} scpefe_workflow_compare_targets;
/* Reads opaque private bytes and an exchange version; missing is a typed cause.
 * A removed record returns its tombstone version even with CAUSE_MISSING. */
typedef struct scpefe_workflow_read_private {
    scpefe_workflow_record_key record;
    uint64_t byte_limit;
} scpefe_workflow_read_private;
/* Exclusive-client namespace exchange: atomic visibility, idempotent operation token.
 * A successful exchange MUST establish required durability, including namespace
 * metadata. Matching readback after failure is visibility evidence only. Removal
 * retains version/tombstone metadata so retries cannot delete a recreated record.
 * Cross-process exclusion must be supplied by composition or explicitly refused. */
typedef struct scpefe_workflow_exchange_private {
    scpefe_workflow_record_key record;
    scpefe_workflow_bytes expected_version, operation_token, value;
    uint32_t mutation, required_durability;
} scpefe_workflow_exchange_private;
/* Bounded discovery; opaque cursor and keys, no decryption or recovery selection. */
typedef struct scpefe_workflow_scan_private {
    scpefe_workflow_bytes name_space, cursor;
    uint32_t item_limit;
} scpefe_workflow_scan_private;
/* Native-owned immutable effect snapshot, valid until effect_destroy even on invalidate. */
typedef struct scpefe_workflow_effect_v1 {
    uint32_t struct_size, contract_version, primitive;
    scpefe_workflow_id id;
    union {
        scpefe_workflow_describe_target describe_target;
        scpefe_workflow_read_target read_target;
        scpefe_workflow_mutate_target mutate_target;
        scpefe_workflow_compare_targets compare_targets;
        scpefe_workflow_read_private read_private;
        scpefe_workflow_exchange_private exchange_private;
        scpefe_workflow_scan_private scan_private;
    } request;
} scpefe_workflow_effect_v1;
/* Safe failure plus mutation uncertainty; raw platform errors must not cross the seam. */
typedef struct scpefe_workflow_failure {
    uint32_t cause, certainty, retry;
} scpefe_workflow_failure;
/* Owned references returned for created/discovered staging objects, at most 256. */
typedef struct scpefe_workflow_artifacts {
    const scpefe_workflow_bytes *items;
    size_t count;
} scpefe_workflow_artifacts;
/* Describe facts and restart-discoverable, client-owned artifacts. */
typedef struct scpefe_workflow_description {
    scpefe_workflow_capabilities_v1 capabilities;
    scpefe_workflow_artifacts artifacts;
} scpefe_workflow_description;
/* Physical mutation facts, independent of document publication success. */
typedef struct scpefe_workflow_mutation_result {
    uint32_t durability;
    scpefe_workflow_artifacts artifacts;
} scpefe_workflow_mutation_result;
/* Alias observation with a witness valid only for its returned epoch. */
typedef struct scpefe_workflow_alias_result {
    uint32_t alias;
    uint64_t epoch;
    scpefe_workflow_bytes witness;
} scpefe_workflow_alias_result;
/* Raw private record plus opaque exchange version; no semantic JSON. */
typedef struct scpefe_workflow_private_result {
    scpefe_workflow_bytes bytes, version;
} scpefe_workflow_private_result;
/* Successful exchange version and established physical durability. */
typedef struct scpefe_workflow_exchange_result {
    scpefe_workflow_bytes version;
    uint32_t durability;
} scpefe_workflow_exchange_result;
/* Bounded keys and continuation; records are read through READ_PRIVATE. */
typedef struct scpefe_workflow_scan_result {
    const scpefe_workflow_bytes *keys;
    size_t count;
    scpefe_workflow_bytes cursor;
} scpefe_workflow_scan_result;
/* Borrowed completion copied synchronously; only the matching id/tag may advance. */
typedef struct scpefe_workflow_completion_v1 {
    uint32_t struct_size, contract_version, primitive;
    scpefe_workflow_id id;
    scpefe_workflow_failure failure;
    union {
        scpefe_workflow_description description;
        scpefe_workflow_bytes bytes;
        scpefe_workflow_mutation_result mutation;
        scpefe_workflow_alias_result alias;
        scpefe_workflow_private_result private_record;
        scpefe_workflow_exchange_result exchange;
        scpefe_workflow_scan_result scan;
    } result;
} scpefe_workflow_completion_v1;
/* Isolated workflow owner; destroy only after callers and outstanding driver work drain. */
typedef struct scpefe_workflow scpefe_workflow;
/* Creates the additive workflow capability; low-level contexts require no storage. */
SCPEFE_API scpefe_status scpefe_workflow_create(uint32_t abi_version,
    uint32_t contract_version, scpefe_workflow **workflow);
/* Destroys the owner and scrubs retained bytes; effect snapshots remain separately owned. */
SCPEFE_API void scpefe_workflow_destroy(scpefe_workflow *workflow);
/* S1 embedding probe issues Describe then Read; never adopts a document or publishes.
 * One probe/effect at a time. Generation must match; all inputs are copied. */
SCPEFE_API scpefe_status scpefe_workflow_begin_read(scpefe_workflow *workflow,
    uint64_t generation, scpefe_workflow_bytes target, uint64_t byte_limit);
/* Copies the outstanding native-issued request. Caller releases the immutable snapshot. */
SCPEFE_API scpefe_status scpefe_workflow_next(scpefe_workflow *workflow,
    scpefe_workflow_effect_v1 **effect);
/* Releases and scrubs a copied effect; may be called after workflow destruction. */
SCPEFE_API void scpefe_workflow_effect_destroy(scpefe_workflow_effect_v1 *effect);
/* Completes exactly one request. Duplicate, stale, concurrent/reentrant calls fail safely. */
SCPEFE_API scpefe_status scpefe_workflow_complete(scpefe_workflow *workflow,
    const scpefe_workflow_completion_v1 *completion);
/* Urgently invalidates adoption before queued work drains. Safe concurrent with complete.
 * This S1 read-only probe can be abandoned; future mutation obligations must be retained. */
SCPEFE_API scpefe_status scpefe_workflow_invalidate(scpefe_workflow *workflow,
    uint64_t *generation);
/* Copies completed probe bytes; failure returns only a bounded safe physical cause.
 * BUFFER_TOO_SMALL reports the required size. No borrowed buffer escapes. */
SCPEFE_API scpefe_status scpefe_workflow_copy_read(scpefe_workflow *workflow,
    uint64_t generation, uint8_t *bytes, size_t capacity, size_t *size,
    scpefe_workflow_failure *failure);

#ifdef __cplusplus
}
#endif
#endif
