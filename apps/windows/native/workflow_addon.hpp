#pragma once
#include <node_api.h>
/* Registers copied request/completion operations; called only in a privileged worker. */
void register_workflow(napi_env env, napi_value exports);
