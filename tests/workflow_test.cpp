#include "scpefe/workflow.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <array>
#include <atomic>
#include <cassert>
#include <cstring>
#include <thread>
#include <vector>

namespace {
scpefe_workflow_completion_v1 completion(const scpefe_workflow_effect_v1 &effect) {
    scpefe_workflow_completion_v1 c{};
    c.struct_size = sizeof(c); c.contract_version = SCPEFE_WORKFLOW_VERSION;
    c.id = effect.id; c.primitive = effect.primitive;
    return c;
}
scpefe_workflow_effect_v1 *next(scpefe_workflow *w) {
    scpefe_workflow_effect_v1 *e = nullptr;
    assert(scpefe_workflow_next(w, &e) == SCPEFE_STATUS_OK && e);
    return e;
}
void describe(scpefe_workflow *w) {
    auto *e = next(w); assert(e->primitive == SCPEFE_EFFECT_DESCRIBE_TARGET);
    auto c = completion(*e);
    c.result.description.capabilities = {sizeof(scpefe_workflow_capabilities_v1), 1,
        SCPEFE_WORKFLOW_MAX_BYTES, 1, 1, 1, SCPEFE_ATOMICITY_IN_PLACE,
        SCPEFE_GUARD_CHECK_BEFORE_WRITE, SCPEFE_DURABILITY_UNKNOWN, 0, 0, 0};
    assert(scpefe_workflow_complete(w, &c) == SCPEFE_STATUS_OK);
    assert(scpefe_workflow_complete(w, &c) == SCPEFE_STATUS_STALE_OPERATION);
    scpefe_workflow_effect_destroy(e);
}
}

int main() {
    static_assert(SCPEFE_ABI_VERSION == 2 && SCPEFE_STATUS_TARGET_PERMISSION_DENIED == 24);
    scpefe_workflow *w = reinterpret_cast<scpefe_workflow *>(1);
    assert(scpefe_workflow_create(1, 1, &w) == SCPEFE_STATUS_UNSUPPORTED_ABI && !w);
    assert(scpefe_workflow_create(2, 2, &w) == SCPEFE_STATUS_UNSUPPORTED_ABI && !w);
    assert(scpefe_workflow_create(2, 1, &w) == SCPEFE_STATUS_OK && w);
    std::array<uint8_t, 3> target{7, 0, 9};
    assert(scpefe_workflow_begin_read(w, 1, {nullptr, 3}, 3) == SCPEFE_STATUS_INVALID_ARGUMENT);
    assert(scpefe_workflow_begin_read(w, 1, {target.data(), 3}, 3) == SCPEFE_STATUS_OK);
    target.fill(0); // Native request owns the input copy, including embedded zero.
    auto *owned = next(w);
    assert(owned->request.describe_target.target.data[0] == 7);
    assert(scpefe_workflow_begin_read(w, 1, {target.data(), 3}, 3) == SCPEFE_STATUS_INVALID_STATE);
    auto malformed = completion(*owned); malformed.struct_size = 0;
    assert(scpefe_workflow_complete(w, &malformed) == SCPEFE_STATUS_INVALID_ARGUMENT);
    malformed = completion(*owned); malformed.contract_version = 2;
    assert(scpefe_workflow_complete(w, &malformed) == SCPEFE_STATUS_UNSUPPORTED_ABI);
    malformed = completion(*owned); malformed.primitive = SCPEFE_EFFECT_READ_TARGET;
    assert(scpefe_workflow_complete(w, &malformed) == SCPEFE_STATUS_INVALID_ARGUMENT);
    malformed = completion(*owned); ++malformed.id.sequence;
    assert(scpefe_workflow_complete(w, &malformed) == SCPEFE_STATUS_STALE_OPERATION);
    describe(w);
    auto *read = next(w); auto c = completion(*read);
    std::array<uint8_t, 4> bytes{1, 0, 3, 4};
    c.result.bytes = {bytes.data(), 4};
    assert(scpefe_workflow_complete(w, &c) == SCPEFE_STATUS_LIMIT_EXCEEDED);
    c.result.bytes = {bytes.data(), 3};
    assert(scpefe_workflow_complete(w, &c) == SCPEFE_STATUS_OK);
    bytes.fill(0);
    std::array<uint8_t, 3> output{}; size_t size = 0; scpefe_workflow_failure failure{};
    assert(scpefe_workflow_copy_read(w, 1, nullptr, 0, &size, &failure) == SCPEFE_STATUS_BUFFER_TOO_SMALL && size == 3);
    assert(scpefe_workflow_copy_read(w, 1, output.data(), 3, &size, &failure) == SCPEFE_STATUS_OK);
    assert(output[0] == 1 && output[1] == 0 && output[2] == 3);
    assert(scpefe_workflow_complete(w, &c) == SCPEFE_STATUS_STALE_OPERATION);
    uint64_t generation = 0;
    assert(scpefe_workflow_invalidate(w, &generation) == SCPEFE_STATUS_OK && generation == 2);
    assert(scpefe_workflow_copy_read(w, 1, output.data(), 3, &size, &failure) == SCPEFE_STATUS_STALE_OPERATION);
    assert(scpefe_workflow_begin_read(w, 1, {target.data(), 3}, 3) == SCPEFE_STATUS_STALE_OPERATION);
    assert(scpefe_workflow_begin_read(w, 2, {target.data(), 3}, 3) == SCPEFE_STATUS_OK);
    describe(w);
    auto *late = next(w); auto cancelled = completion(*late);
    assert(scpefe_workflow_invalidate(w, &generation) == SCPEFE_STATUS_OK);
    assert(scpefe_workflow_complete(w, &cancelled) == SCPEFE_STATUS_STALE_OPERATION);
    assert(scpefe_workflow_begin_read(w, generation, {target.data(), 3}, 3) == SCPEFE_STATUS_OK);
    auto *errorEffect = next(w); auto failed = completion(*errorEffect);
    failed.failure = {SCPEFE_CAUSE_PERMISSION, SCPEFE_MUTATION_NOT_ATTEMPTED, SCPEFE_RETRY_USER_ACTION};
    assert(scpefe_workflow_complete(w, &failed) == SCPEFE_STATUS_OK);
    assert(scpefe_workflow_copy_read(w, generation, nullptr, 0, &size, &failure) == SCPEFE_STATUS_HOST_ERROR);
    assert(failure.cause == SCPEFE_CAUSE_PERMISSION && size == 0);
    scpefe_workflow_destroy(w);
    // Snapshots own their lifetime independently of completion, invalidation, and owner.
    assert(owned->request.describe_target.target.data[0] == 7);
    scpefe_workflow_effect_destroy(owned); scpefe_workflow_effect_destroy(read);
    scpefe_workflow_effect_destroy(late); scpefe_workflow_effect_destroy(errorEffect);

    // Concurrent/reentrant completion cannot advance two continuations.
    assert(scpefe_workflow_create(2, 1, &w) == SCPEFE_STATUS_OK);
    assert(scpefe_workflow_begin_read(w, 1, {target.data(), 3}, SCPEFE_WORKFLOW_MAX_BYTES) == SCPEFE_STATUS_OK);
    describe(w); auto *race = next(w); auto concurrent = completion(*race);
    std::vector<uint8_t> large(SCPEFE_WORKFLOW_MAX_BYTES, 42);
    concurrent.result.bytes = {large.data(), large.size()};
    std::atomic<bool> start{false}; std::array<scpefe_status, 2> statuses{};
    std::thread a([&] { while (!start.load()) {} statuses[0] = scpefe_workflow_complete(w, &concurrent); });
    std::thread b([&] { while (!start.load()) {} statuses[1] = scpefe_workflow_complete(w, &concurrent); });
    start = true; a.join(); b.join();
    assert((statuses[0] == SCPEFE_STATUS_OK) != (statuses[1] == SCPEFE_STATUS_OK));
    assert(statuses[0] == SCPEFE_STATUS_INVALID_STATE || statuses[1] == SCPEFE_STATUS_INVALID_STATE
        || statuses[0] == SCPEFE_STATUS_STALE_OPERATION || statuses[1] == SCPEFE_STATUS_STALE_OPERATION);
    assert(scpefe_workflow_invalidate(w, &generation) == SCPEFE_STATUS_OK);
    assert(scpefe_workflow_begin_read(w, generation, {target.data(), 3}, large.size()) == SCPEFE_STATUS_OK);
    describe(w); auto *inflight = next(w); auto old = completion(*inflight);
    old.result.bytes = {large.data(), large.size()};
    std::thread completing([&] { const auto status = scpefe_workflow_complete(w, &old);
        assert(status == SCPEFE_STATUS_OK || status == SCPEFE_STATUS_STALE_OPERATION); });
    assert(scpefe_workflow_invalidate(w, &generation) == SCPEFE_STATUS_OK);
    completing.join();
    assert(scpefe_workflow_copy_read(w, old.id.generation, nullptr, 0, &size, &failure) == SCPEFE_STATUS_STALE_OPERATION);
    scpefe_workflow_effect_destroy(inflight);
    scpefe_workflow_effect_destroy(race); scpefe_workflow_destroy(w);
}
