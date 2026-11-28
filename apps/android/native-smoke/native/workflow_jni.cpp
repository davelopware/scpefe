#include "scpefe/workflow.h"
#include <jni.h>
#include <sodium.h>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace {
std::mutex registry_mutex;
std::unordered_map<jlong, std::shared_ptr<scpefe_workflow>> registry;
jlong next_handle = 1;
std::shared_ptr<scpefe_workflow> lookup(jlong handle) {
    std::lock_guard lock(registry_mutex);
    auto it = registry.find(handle); return it == registry.end() ? nullptr : it->second;
}
bool copy(JNIEnv *env, jbyteArray input, std::vector<uint8_t> &output, size_t maximum) {
    if (!input) return false;
    auto size = env->GetArrayLength(input);
    if (static_cast<size_t>(size) > maximum) return false;
    output.resize(size);
    if (size) env->GetByteArrayRegion(input, 0, size, reinterpret_cast<jbyte *>(output.data()));
    return !env->ExceptionCheck();
}
jbyteArray bytes(JNIEnv *env, const uint8_t *data, size_t size) {
    auto result = env->NewByteArray(static_cast<jsize>(size));
    if (result && size) env->SetByteArrayRegion(result, 0, static_cast<jsize>(size),
        reinterpret_cast<const jbyte *>(data));
    return result;
}
}
extern "C" JNIEXPORT jlong JNICALL
Java_org_scpefe_nativecore_NativeWorkflow_nativeCreate(JNIEnv *, jclass, jint abi, jint contract) {
    try {
        scpefe_workflow *raw = nullptr;
        if (scpefe_workflow_create(abi, contract, &raw) != SCPEFE_STATUS_OK) return 0;
        std::shared_ptr<scpefe_workflow> owner(raw, scpefe_workflow_destroy);
        std::lock_guard lock(registry_mutex);
        if (next_handle <= 0 || next_handle == INT64_MAX) return 0;
        const auto handle = next_handle++; registry.emplace(handle, std::move(owner)); return handle;
    } catch (...) { return 0; }
}
extern "C" JNIEXPORT void JNICALL
Java_org_scpefe_nativecore_NativeWorkflow_nativeDestroy(JNIEnv *, jclass, jlong handle) {
    std::shared_ptr<scpefe_workflow> owner;
    { std::lock_guard lock(registry_mutex); auto it = registry.find(handle);
      if (it != registry.end()) { owner = std::move(it->second); registry.erase(it); } }
}
extern "C" JNIEXPORT jint JNICALL
Java_org_scpefe_nativecore_NativeWorkflow_nativeBeginRead(JNIEnv *env, jclass,
        jlong handle, jlong generation, jbyteArray input, jint limit) {
    try {
        auto owner = lookup(handle); std::vector<uint8_t> target;
        if (!owner || generation <= 0 || limit <= 0 || !copy(env, input, target, SCPEFE_WORKFLOW_MAX_REFERENCE))
            return SCPEFE_STATUS_INVALID_ARGUMENT;
        return scpefe_workflow_begin_read(owner.get(), generation, {target.data(), target.size()}, limit);
    } catch (...) { return SCPEFE_STATUS_OUT_OF_MEMORY; }
}
extern "C" JNIEXPORT jobject JNICALL
Java_org_scpefe_nativecore_NativeWorkflow_nativeNext(JNIEnv *env, jclass, jlong handle) {
    try {
        auto owner = lookup(handle); if (!owner) return nullptr;
        scpefe_workflow_effect_v1 *raw = nullptr;
        if (scpefe_workflow_next(owner.get(), &raw) != SCPEFE_STATUS_OK) return nullptr;
        std::unique_ptr<scpefe_workflow_effect_v1, decltype(&scpefe_workflow_effect_destroy)>
            effect(raw, scpefe_workflow_effect_destroy);
        const auto target = raw->primitive == SCPEFE_EFFECT_DESCRIBE_TARGET
            ? raw->request.describe_target.target : raw->request.read_target.target;
        jclass type = env->FindClass("org/scpefe/nativecore/NativeWorkflow$Effect");
        if (!type) return nullptr;
        jmethodID ctor = env->GetMethodID(type, "<init>", "(IJJ[BI)V"); if (!ctor) return nullptr;
        auto copied = bytes(env, target.data, target.size()); if (!copied) return nullptr;
        return env->NewObject(type, ctor, static_cast<jint>(raw->primitive),
            static_cast<jlong>(raw->id.generation), static_cast<jlong>(raw->id.sequence), copied,
            raw->primitive == SCPEFE_EFFECT_READ_TARGET ? static_cast<jint>(raw->request.read_target.byte_limit) : 0);
    } catch (...) { return nullptr; }
}
extern "C" JNIEXPORT jint JNICALL
Java_org_scpefe_nativecore_NativeWorkflow_nativeComplete(JNIEnv *env, jclass, jlong handle,
        jint primitive, jlong generation, jlong sequence, jint cause, jint certainty,
        jint retry, jlongArray capabilities, jbyteArray input) {
    try {
        auto owner = lookup(handle); if (!owner || generation <= 0 || sequence <= 0) return SCPEFE_STATUS_INVALID_ARGUMENT;
        scpefe_workflow_completion_v1 c{};
        c.struct_size = sizeof(c); c.contract_version = SCPEFE_WORKFLOW_VERSION;
        c.primitive = primitive; c.id = {static_cast<uint64_t>(generation), static_cast<uint64_t>(sequence)};
        c.failure = {static_cast<uint32_t>(cause), static_cast<uint32_t>(certainty), static_cast<uint32_t>(retry)};
        std::vector<uint8_t> data;
        if (!cause && primitive == SCPEFE_EFFECT_DESCRIBE_TARGET) {
            if (!capabilities || env->GetArrayLength(capabilities) != 11) return SCPEFE_STATUS_INVALID_ARGUMENT;
            jlong v[11]; env->GetLongArrayRegion(capabilities, 0, 11, v);
            if (env->ExceptionCheck()) return SCPEFE_STATUS_INVALID_ARGUMENT;
            if (v[0] <= 0) return SCPEFE_STATUS_INVALID_ARGUMENT;
            for (size_t i = 1; i < 11; ++i) if (v[i] < 0 || v[i] > UINT32_MAX) return SCPEFE_STATUS_INVALID_ARGUMENT;
            c.result.description.capabilities = {sizeof(scpefe_workflow_capabilities_v1),
                static_cast<uint64_t>(v[0]), static_cast<uint64_t>(v[1]),
                static_cast<uint32_t>(v[2]), static_cast<uint32_t>(v[3]), static_cast<uint32_t>(v[4]),
                static_cast<uint32_t>(v[5]), static_cast<uint32_t>(v[6]), static_cast<uint32_t>(v[7]),
                static_cast<uint32_t>(v[8]), static_cast<uint32_t>(v[9]), static_cast<uint32_t>(v[10])};
        } else if (!cause && primitive == SCPEFE_EFFECT_READ_TARGET) {
            if (!copy(env, input, data, SCPEFE_WORKFLOW_MAX_BYTES)) return SCPEFE_STATUS_INVALID_ARGUMENT;
            c.result.bytes = {data.data(), data.size()};
        } else if (!cause) return SCPEFE_STATUS_INVALID_ARGUMENT;
        const auto status = scpefe_workflow_complete(owner.get(), &c);
        if (!data.empty()) sodium_memzero(data.data(), data.size());
        return status;
    } catch (...) { return SCPEFE_STATUS_OUT_OF_MEMORY; }
}
extern "C" JNIEXPORT jlong JNICALL
Java_org_scpefe_nativecore_NativeWorkflow_nativeInvalidate(JNIEnv *, jclass, jlong handle) {
    auto owner = lookup(handle); uint64_t generation = 0;
    return owner && scpefe_workflow_invalidate(owner.get(), &generation) == SCPEFE_STATUS_OK
        ? static_cast<jlong>(generation) : 0;
}
extern "C" JNIEXPORT jobject JNICALL
Java_org_scpefe_nativecore_NativeWorkflow_nativeCopyRead(JNIEnv *env, jclass, jlong handle, jlong generation) {
    try {
        auto owner = lookup(handle); if (!owner) return nullptr;
        size_t size = 0; scpefe_workflow_failure failure{};
        auto status = scpefe_workflow_copy_read(owner.get(), generation, nullptr, 0, &size, &failure);
        std::vector<uint8_t> data(size);
        if (status == SCPEFE_STATUS_BUFFER_TOO_SMALL || status == SCPEFE_STATUS_OK)
            status = scpefe_workflow_copy_read(owner.get(), generation, data.data(), data.size(), &size, &failure);
        jclass type = env->FindClass("org/scpefe/nativecore/NativeWorkflow$Result");
        if (!type) return nullptr;
        jmethodID ctor = env->GetMethodID(type, "<init>", "(IIII[B)V"); if (!ctor) return nullptr;
        auto copied = status == SCPEFE_STATUS_OK ? bytes(env, data.data(), size) : nullptr;
        if (!data.empty()) sodium_memzero(data.data(), data.size());
        if (env->ExceptionCheck()) return nullptr;
        return env->NewObject(type, ctor, status, static_cast<jint>(failure.cause),
            static_cast<jint>(failure.certainty), static_cast<jint>(failure.retry), copied);
    } catch (...) { return nullptr; }
}
