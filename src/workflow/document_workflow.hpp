#pragma once

#include "scpefe/workflow.h"
#include <atomic>
#include <mutex>
#include <vector>

namespace scpefe::workflow {

/* Owns generation-bound continuations; hosts execute effects without callbacks. */
class DocumentWorkflow {
public:
    /* Scrubs all retained probe bytes. */
    ~DocumentWorkflow();
    /* Starts the S1 embedding read probe, copying the opaque target. */
    scpefe_status begin_read(uint64_t generation, scpefe_workflow_bytes target, uint64_t limit);
    /* Copies an immutable effect and its byte storage for the host driver. */
    scpefe_status next(scpefe_workflow_effect_v1 **effect);
    /* Validates and consumes one matching typed completion. */
    scpefe_status complete(const scpefe_workflow_completion_v1 &completion);
    /* Invalidates old adoption immediately, including during a completion copy. */
    scpefe_status invalidate(uint64_t &generation);
    /* Copies the completed result, rejecting any invalidated generation. */
    scpefe_status copy_read(uint64_t generation, uint8_t *bytes, size_t capacity,
        size_t &size, scpefe_workflow_failure &failure);

private:
    /* Discards state made obsolete by an urgent invalidation. */
    void synchronize_generation();
    /* Clears owned byte arrays before releasing their storage. */
    void clear();
    std::mutex mutex_;
    std::atomic<uint64_t> generation_{1};
    uint64_t active_generation_ = 1, sequence_ = 0, limit_ = 0;
    uint32_t pending_ = 0;
    bool finished_ = false;
    std::vector<uint8_t> target_, result_;
    scpefe_workflow_failure failure_{};
};

} // namespace scpefe::workflow
