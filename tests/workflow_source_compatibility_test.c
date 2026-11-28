#include "scpefe/workflow.h"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>

static scpefe_status clock_ms(void *unused, uint64_t *value) {
    (void)unused; *value = 1234; return SCPEFE_STATUS_OK;
}
int main(void) {
    const scpefe_host_services_v1 host = {sizeof(host), SCPEFE_ABI_VERSION, NULL, clock_ms};
    scpefe_context *context = NULL;
    scpefe_workflow *workflow = NULL;
    scpefe_health_info_v1 health = {0}; health.struct_size = sizeof(health);
    assert(scpefe_context_create(&host, &context) == SCPEFE_STATUS_OK);
    assert(scpefe_context_health(context, &health) == SCPEFE_STATUS_OK);
    assert(health.host_monotonic_time_ms == 1234);
    assert(scpefe_workflow_create(SCPEFE_ABI_VERSION, SCPEFE_WORKFLOW_VERSION, &workflow) == SCPEFE_STATUS_OK);
    scpefe_workflow_destroy(workflow); scpefe_context_destroy(context);
    return 0;
}
