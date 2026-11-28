#include "scpefe/workflow.h"
#include "workflow/document_workflow.hpp"
#include <cstdlib>
#include <new>

extern "C" void sodium_memzero(void *, size_t);

/* Owns the implementation behind the independent additive C capability. */
struct scpefe_workflow { scpefe::workflow::DocumentWorkflow implementation; };

extern "C" scpefe_status scpefe_workflow_create(uint32_t abi, uint32_t contract,
        scpefe_workflow **output) {
    if (!output) return SCPEFE_STATUS_INVALID_ARGUMENT;
    *output = nullptr;
    if (abi != SCPEFE_ABI_VERSION || contract != SCPEFE_WORKFLOW_VERSION)
        return SCPEFE_STATUS_UNSUPPORTED_ABI;
    try { *output = new scpefe_workflow; return SCPEFE_STATUS_OK; }
    catch (const std::bad_alloc &) { return SCPEFE_STATUS_OUT_OF_MEMORY; }
}
extern "C" void scpefe_workflow_destroy(scpefe_workflow *workflow) { delete workflow; }
extern "C" scpefe_status scpefe_workflow_begin_read(scpefe_workflow *workflow,
        uint64_t generation, scpefe_workflow_bytes target, uint64_t limit) {
    if (!workflow) return SCPEFE_STATUS_INVALID_ARGUMENT;
    try { return workflow->implementation.begin_read(generation, target, limit); }
    catch (const std::bad_alloc &) { return SCPEFE_STATUS_OUT_OF_MEMORY; }
}
extern "C" scpefe_status scpefe_workflow_next(scpefe_workflow *workflow,
        scpefe_workflow_effect_v1 **effect) {
    if (!effect) return SCPEFE_STATUS_INVALID_ARGUMENT;
    *effect = nullptr;
    if (!workflow) return SCPEFE_STATUS_INVALID_ARGUMENT;
    return workflow->implementation.next(effect);
}
extern "C" void scpefe_workflow_effect_destroy(scpefe_workflow_effect_v1 *effect) {
    if (!effect) return;
    const size_t size = effect->primitive == SCPEFE_EFFECT_DESCRIBE_TARGET
        ? effect->request.describe_target.target.size : effect->request.read_target.target.size;
    sodium_memzero(effect, sizeof(*effect) + size); std::free(effect);
}
extern "C" scpefe_status scpefe_workflow_complete(scpefe_workflow *workflow,
        const scpefe_workflow_completion_v1 *completion) {
    if (!workflow || !completion || completion->struct_size < sizeof(*completion))
        return SCPEFE_STATUS_INVALID_ARGUMENT;
    if (completion->contract_version != SCPEFE_WORKFLOW_VERSION)
        return SCPEFE_STATUS_UNSUPPORTED_ABI;
    try { return workflow->implementation.complete(*completion); }
    catch (const std::bad_alloc &) { return SCPEFE_STATUS_OUT_OF_MEMORY; }
}
extern "C" scpefe_status scpefe_workflow_invalidate(scpefe_workflow *workflow,
        uint64_t *generation) {
    if (!workflow || !generation) return SCPEFE_STATUS_INVALID_ARGUMENT;
    return workflow->implementation.invalidate(*generation);
}
extern "C" scpefe_status scpefe_workflow_copy_read(scpefe_workflow *workflow,
        uint64_t generation, uint8_t *bytes, size_t capacity, size_t *size,
        scpefe_workflow_failure *failure) {
    if (!workflow || !size || !failure) return SCPEFE_STATUS_INVALID_ARGUMENT;
    return workflow->implementation.copy_read(generation, bytes, capacity, *size, *failure);
}
