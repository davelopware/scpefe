#include "workflow_addon.hpp"
#include "durable_file.hpp"
#include "scpefe/workflow.h"
#include <array>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
void check(napi_status status) { if (status != napi_ok) throw std::runtime_error("invalid workflow input"); }
napi_value property(napi_env env, napi_value value, const char *name) {
    napi_value result; check(napi_get_named_property(env, value, name, &result)); return result;
}
uint64_t integer(napi_env env, napi_value value) {
    uint64_t result; bool lossless;
    check(napi_get_value_bigint_uint64(env, value, &result, &lossless));
    if (!lossless) throw std::runtime_error("invalid workflow integer");
    return result;
}
uint32_t number(napi_env env, napi_value value) {
    double result; check(napi_get_value_double(env, value, &result));
    if (!(result >= 0 && result <= UINT32_MAX) || result != static_cast<uint32_t>(result))
        throw std::runtime_error("invalid workflow number");
    return static_cast<uint32_t>(result);
}
scpefe_workflow_bytes buffer(napi_env env, napi_value value) {
    bool valid = false; check(napi_is_buffer(env, value, &valid));
    if (!valid) throw std::runtime_error("invalid workflow bytes");
    void *data; size_t size; check(napi_get_buffer_info(env, value, &data, &size));
    return {static_cast<uint8_t *>(data), size};
}
void set(napi_env env, napi_value value, const char *name, napi_value field) {
    check(napi_set_named_property(env, value, name, field));
}
void set_number(napi_env env, napi_value value, const char *name, uint32_t field) {
    napi_value result; check(napi_create_uint32(env, field, &result)); set(env, value, name, result);
}
void set_integer(napi_env env, napi_value value, const char *name, uint64_t field) {
    napi_value result; check(napi_create_bigint_uint64(env, field, &result)); set(env, value, name, result);
}
void set_bytes(napi_env env, napi_value value, const char *name, scpefe_workflow_bytes field) {
    napi_value result; check(napi_create_buffer_copy(env, field.size, field.data, nullptr, &result));
    set(env, value, name, result);
}
napi_value object(napi_env env) { napi_value value; check(napi_create_object(env, &value)); return value; }
void status(scpefe_status result) {
    if (result != SCPEFE_STATUS_OK) throw result;
}
scpefe_workflow *handle(napi_env env, napi_value value) {
    void *result = nullptr; check(napi_get_value_external(env, value, &result));
    if (!result) throw std::runtime_error("invalid workflow handle");
    return static_cast<scpefe_workflow *>(result);
}
void finalize(napi_env, void *data, void *) { scpefe_workflow_destroy(static_cast<scpefe_workflow *>(data)); }
std::filesystem::path path(napi_env env, napi_value value) {
    size_t size; check(napi_get_value_string_utf8(env, value, nullptr, 0, &size));
    std::string result(size + 1, '\0');
    check(napi_get_value_string_utf8(env, value, result.data(), result.size(), &size));
    result.resize(size);
    if (result.find('\0') != std::string::npos) throw std::runtime_error("invalid path");
    return std::filesystem::u8path(result);
}
napi_value dispatch(napi_env env, napi_callback_info info) {
    try {
        size_t count = 4; napi_value args[4]; void *method = nullptr;
        check(napi_get_cb_info(env, info, &count, args, nullptr, &method));
        const auto op = reinterpret_cast<uintptr_t>(method);
        napi_value result = object(env);
        if (op == 1) {
            if (count) throw std::runtime_error("invalid workflow input");
            scpefe_workflow *workflow = nullptr;
            status(scpefe_workflow_create(SCPEFE_ABI_VERSION, SCPEFE_WORKFLOW_VERSION, &workflow));
            if (napi_create_external(env, workflow, finalize, nullptr, &result) != napi_ok) {
                scpefe_workflow_destroy(workflow); throw std::runtime_error("workflow allocation failed");
            }
        } else if (op == 2) {
            if (count != 4) throw std::runtime_error("invalid workflow input");
            status(scpefe_workflow_begin_read(handle(env, args[0]), integer(env, args[1]),
                buffer(env, args[2]), number(env, args[3])));
        } else if (op == 3) {
            if (count != 1) throw std::runtime_error("invalid workflow input");
            scpefe_workflow_effect_v1 *raw = nullptr;
            status(scpefe_workflow_next(handle(env, args[0]), &raw));
            std::unique_ptr<scpefe_workflow_effect_v1, decltype(&scpefe_workflow_effect_destroy)>
                effect(raw, scpefe_workflow_effect_destroy);
            set_number(env, result, "primitive", raw->primitive);
            set_integer(env, result, "generation", raw->id.generation);
            set_integer(env, result, "sequence", raw->id.sequence);
            if (raw->primitive == SCPEFE_EFFECT_DESCRIBE_TARGET)
                set_bytes(env, result, "target", raw->request.describe_target.target);
            else if (raw->primitive == SCPEFE_EFFECT_READ_TARGET) {
                set_bytes(env, result, "target", raw->request.read_target.target);
                set_number(env, result, "byteLimit", static_cast<uint32_t>(raw->request.read_target.byte_limit));
            } else throw std::runtime_error("unsupported workflow effect");
        } else if (op == 4) {
            if (count != 3) throw std::runtime_error("invalid workflow input");
            scpefe_workflow_completion_v1 c{};
            c.struct_size = sizeof(c); c.contract_version = SCPEFE_WORKFLOW_VERSION;
            c.primitive = number(env, property(env, args[1], "primitive"));
            c.id = {integer(env, property(env, args[1], "generation")),
                integer(env, property(env, args[1], "sequence"))};
            c.failure = {number(env, property(env, args[2], "cause")),
                number(env, property(env, args[2], "certainty")),
                number(env, property(env, args[2], "retry"))};
            if (!c.failure.cause && c.primitive == SCPEFE_EFFECT_DESCRIBE_TARGET) {
                const auto caps = property(env, args[2], "capabilities");
                auto &v = c.result.description.capabilities;
                v.struct_size = sizeof(v); v.epoch = integer(env, property(env, caps, "epoch"));
                v.max_bytes = number(env, property(env, caps, "maxBytes"));
                v.readable = number(env, property(env, caps, "readable"));
                v.writable = number(env, property(env, caps, "writable"));
                v.fresh_read = number(env, property(env, caps, "freshRead"));
                v.atomicity = number(env, property(env, caps, "atomicity"));
                v.guard = number(env, property(env, caps, "guard"));
                v.durability = number(env, property(env, caps, "durability"));
                v.exclusive_create = number(env, property(env, caps, "exclusiveCreate"));
                v.reserved_empty = number(env, property(env, caps, "reservedEmpty"));
                v.conditional_remove = number(env, property(env, caps, "conditionalRemove"));
            } else if (!c.failure.cause && c.primitive == SCPEFE_EFFECT_READ_TARGET)
                c.result.bytes = buffer(env, property(env, args[2], "bytes"));
            else if (!c.failure.cause) throw std::runtime_error("unsupported workflow completion");
            status(scpefe_workflow_complete(handle(env, args[0]), &c));
        } else if (op == 5) {
            if (count != 1) throw std::runtime_error("invalid workflow input");
            uint64_t generation; status(scpefe_workflow_invalidate(handle(env, args[0]), &generation));
            check(napi_create_bigint_uint64(env, generation, &result));
        } else if (op == 6) {
            if (count != 2) throw std::runtime_error("invalid workflow input");
            auto *workflow = handle(env, args[0]); const auto generation = integer(env, args[1]);
            size_t size = 0; scpefe_workflow_failure failure{};
            auto code = scpefe_workflow_copy_read(workflow, generation, nullptr, 0, &size, &failure);
            if (code == SCPEFE_STATUS_HOST_ERROR) {
                set_number(env, result, "cause", failure.cause);
                set_number(env, result, "certainty", failure.certainty);
                set_number(env, result, "retry", failure.retry);
            } else {
                if (code != SCPEFE_STATUS_BUFFER_TOO_SMALL) status(code);
                std::vector<uint8_t> bytes(size);
                status(scpefe_workflow_copy_read(workflow, generation, bytes.data(), bytes.size(), &size, &failure));
                set_number(env, result, "cause", 0); set_bytes(env, result, "bytes", {bytes.data(), size});
            }
        } else if (op >= 7 && op <= 9) {
            if (count != (op == 8 ? 2u : 1u)) throw std::runtime_error("invalid workflow input");
            if (op == 7) { bool supported = scpefe::host::DurableFile::supported(path(env, args[0]));
                check(napi_get_boolean(env, supported, &result)); }
            else if (op == 8) scpefe::host::DurableFile::replace(path(env, args[0]), path(env, args[1]));
            else scpefe::host::DurableFile::flush(path(env, args[0]));
        }
        return result;
    } catch (scpefe_status code) {
        napi_value error = object(env); set_number(env, error, "status", code);
        napi_value message; napi_create_string_utf8(env, "Workflow request refused", NAPI_AUTO_LENGTH, &message);
        napi_value exception; napi_create_error(env, nullptr, message, &exception);
        set_number(env, exception, "status", code); napi_throw(env, exception); return nullptr;
    } catch (...) { napi_throw_error(env, "WORKFLOW_INPUT", "Workflow request refused"); return nullptr; }
}
}
void register_workflow(napi_env env, napi_value exports) {
    constexpr std::array<const char *, 9> names{"workflowCreate", "workflowBeginRead", "workflowNext",
        "workflowComplete", "workflowInvalidate", "workflowCopyRead", "workflowDurabilitySupported",
        "workflowDurableReplace", "workflowDurableFlush"};
    for (size_t i = 0; i < names.size(); ++i) {
        napi_property_descriptor descriptor{names[i], nullptr, dispatch, nullptr, nullptr, nullptr,
            napi_default, reinterpret_cast<void *>(i + 1)};
        if (napi_define_properties(env, exports, 1, &descriptor) != napi_ok) {
            napi_throw_error(env, "WORKFLOW_INPUT", "Workflow registration failed"); return;
        }
    }
}
