#include "workflow/document_workflow.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>

extern "C" void sodium_memzero(void *, size_t);

namespace scpefe::workflow {
namespace {
bool span(scpefe_workflow_bytes value, size_t limit) {
    return value.size <= limit && (value.size == 0 || value.data);
}
bool capabilities(const scpefe_workflow_capabilities_v1 &c) {
    return c.struct_size >= sizeof(c) && c.epoch != 0 && c.max_bytes != 0
        && c.max_bytes <= SCPEFE_WORKFLOW_MAX_BYTES && c.readable <= 1
        && c.writable <= 1 && c.fresh_read <= 1 && c.atomicity <= SCPEFE_ATOMICITY_REPLACE
        && c.guard <= SCPEFE_GUARD_ATOMIC_COMPARE && c.durability <= SCPEFE_DURABILITY_NAMESPACE
        && c.exclusive_create <= 1 && c.reserved_empty <= 1 && c.conditional_remove <= 1;
}
}

DocumentWorkflow::~DocumentWorkflow() { clear(); }
void DocumentWorkflow::clear() {
    if (!target_.empty()) sodium_memzero(target_.data(), target_.size());
    if (!result_.empty()) sodium_memzero(result_.data(), result_.size());
    target_.clear(); result_.clear(); pending_ = 0; finished_ = false; failure_ = {};
}
void DocumentWorkflow::synchronize_generation() {
    const auto current = generation_.load();
    if (current != active_generation_) { clear(); active_generation_ = current; }
}
scpefe_status DocumentWorkflow::begin_read(uint64_t generation,
        scpefe_workflow_bytes target, uint64_t limit) {
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return SCPEFE_STATUS_INVALID_STATE;
    synchronize_generation();
    if (generation != active_generation_) return SCPEFE_STATUS_STALE_OPERATION;
    if (pending_) return SCPEFE_STATUS_INVALID_STATE;
    if (!span(target, SCPEFE_WORKFLOW_MAX_REFERENCE) || !target.size
        || !limit || limit > SCPEFE_WORKFLOW_MAX_BYTES) return SCPEFE_STATUS_INVALID_ARGUMENT;
    if (sequence_ >= std::numeric_limits<uint64_t>::max() - 2) return SCPEFE_STATUS_LIMIT_EXCEEDED;
    // Copy before clearing: caller bytes may originate from an independently owned effect.
    std::vector<uint8_t> copied(target.data, target.data + target.size);
    clear(); target_ = std::move(copied); limit_ = limit;
    ++sequence_; pending_ = SCPEFE_EFFECT_DESCRIBE_TARGET;
    return generation_.load() == generation ? SCPEFE_STATUS_OK : SCPEFE_STATUS_STALE_OPERATION;
}
scpefe_status DocumentWorkflow::next(scpefe_workflow_effect_v1 **output) {
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return SCPEFE_STATUS_INVALID_STATE;
    synchronize_generation();
    if (!pending_) return SCPEFE_STATUS_INVALID_STATE;
    auto *effect = static_cast<scpefe_workflow_effect_v1 *>(
        std::calloc(1, sizeof(scpefe_workflow_effect_v1) + target_.size()));
    if (!effect) return SCPEFE_STATUS_OUT_OF_MEMORY;
    effect->struct_size = sizeof(*effect); effect->contract_version = SCPEFE_WORKFLOW_VERSION;
    effect->primitive = pending_; effect->id = {active_generation_, sequence_};
    auto *data = reinterpret_cast<uint8_t *>(effect + 1);
    std::memcpy(data, target_.data(), target_.size());
    const scpefe_workflow_bytes target{data, target_.size()};
    if (pending_ == SCPEFE_EFFECT_DESCRIBE_TARGET) effect->request.describe_target.target = target;
    else effect->request.read_target = {target, limit_};
    *output = effect;
    return SCPEFE_STATUS_OK;
}
scpefe_status DocumentWorkflow::complete(const scpefe_workflow_completion_v1 &c) {
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return SCPEFE_STATUS_INVALID_STATE;
    synchronize_generation();
    if (!pending_ || c.id.generation != active_generation_ || c.id.sequence != sequence_)
        return SCPEFE_STATUS_STALE_OPERATION;
    if (c.primitive != pending_ || c.failure.cause > SCPEFE_CAUSE_LIMIT
        || c.failure.certainty != SCPEFE_MUTATION_NOT_ATTEMPTED
        || c.failure.retry > SCPEFE_RETRY_UNSUPPORTED) return SCPEFE_STATUS_INVALID_ARGUMENT;
    if (c.failure.cause != SCPEFE_CAUSE_NONE) {
        failure_ = c.failure; pending_ = 0; finished_ = true;
    } else if (pending_ == SCPEFE_EFFECT_DESCRIBE_TARGET) {
        const auto &d = c.result.description;
        if (!capabilities(d.capabilities) || d.artifacts.count != 0)
            return SCPEFE_STATUS_INVALID_ARGUMENT; // probe requests no operation token
        if (!d.capabilities.readable || !d.capabilities.fresh_read) {
            failure_ = {SCPEFE_CAUSE_UNSUPPORTED, SCPEFE_MUTATION_NOT_ATTEMPTED, SCPEFE_RETRY_UNSUPPORTED};
            pending_ = 0; finished_ = true;
        } else {
            limit_ = std::min(limit_, d.capabilities.max_bytes);
            ++sequence_; pending_ = SCPEFE_EFFECT_READ_TARGET;
        }
    } else {
        if (!span(c.result.bytes, limit_)) return SCPEFE_STATUS_LIMIT_EXCEEDED;
        std::vector<uint8_t> copied;
        if (c.result.bytes.size) copied.assign(c.result.bytes.data, c.result.bytes.data + c.result.bytes.size);
        result_ = std::move(copied); pending_ = 0; finished_ = true;
    }
    // Urgent invalidation does not wait for the bounded byte copy above.
    return generation_.load() == c.id.generation ? SCPEFE_STATUS_OK : SCPEFE_STATUS_STALE_OPERATION;
}
scpefe_status DocumentWorkflow::invalidate(uint64_t &generation) {
    auto current = generation_.load();
    do {
        if (current == std::numeric_limits<uint64_t>::max()) return SCPEFE_STATUS_LIMIT_EXCEEDED;
    } while (!generation_.compare_exchange_weak(current, current + 1));
    generation = current + 1;
    return SCPEFE_STATUS_OK;
}
scpefe_status DocumentWorkflow::copy_read(uint64_t generation, uint8_t *bytes,
        size_t capacity, size_t &size, scpefe_workflow_failure &failure) {
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return SCPEFE_STATUS_INVALID_STATE;
    synchronize_generation(); size = 0; failure = {};
    if (generation != active_generation_) return SCPEFE_STATUS_STALE_OPERATION;
    if (!finished_) return SCPEFE_STATUS_INVALID_STATE;
    failure = failure_;
    if (failure.cause) return SCPEFE_STATUS_HOST_ERROR;
    size = result_.size();
    if (capacity < size) return SCPEFE_STATUS_BUFFER_TOO_SMALL;
    if (size && !bytes) return SCPEFE_STATUS_INVALID_ARGUMENT;
    if (size) std::memcpy(bytes, result_.data(), size);
    if (generation_.load() != generation) {
        if (size) sodium_memzero(bytes, size);
        size = 0; return SCPEFE_STATUS_STALE_OPERATION;
    }
    return SCPEFE_STATUS_OK;
}
} // namespace scpefe::workflow
