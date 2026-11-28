#include <stdio.h>

#if defined(_WIN32)
#    include <windows.h>
typedef HMODULE library_handle;
typedef FARPROC symbol_pointer;

static library_handle open_library(const char *path)
{
    return LoadLibraryA(path);
}

static symbol_pointer find_symbol(library_handle library, const char *name)
{
    return GetProcAddress(library, name);
}

static void close_library(library_handle library)
{
    FreeLibrary(library);
}
#else
#    include <dlfcn.h>
typedef void *library_handle;
typedef void *symbol_pointer;

static library_handle open_library(const char *path)
{
    return dlopen(path, RTLD_NOW | RTLD_LOCAL);
}

static symbol_pointer find_symbol(library_handle library, const char *name)
{
    return dlsym(library, name);
}

static void close_library(library_handle library)
{
    dlclose(library);
}
#endif

int main(int argc, char **argv)
{
    static const char *required[] = {
        "scpefe_abi_version",
        "scpefe_workflow_create",
        "scpefe_workflow_destroy",
        "scpefe_workflow_begin_read",
        "scpefe_workflow_next",
        "scpefe_workflow_effect_destroy",
        "scpefe_workflow_complete",
        "scpefe_workflow_invalidate",
        "scpefe_workflow_copy_read",
        "scpefe_context_create",
        "scpefe_context_destroy",
        "scpefe_context_health",
        "scpefe_container_create",
        "scpefe_container_open",
        "scpefe_container_diagnostic_json",
        "scpefe_container_unlock",
        "scpefe_container_read",
        "scpefe_container_prepare_save",
        "scpefe_container_prepare_merge",
        "scpefe_container_assess_merge",
        "scpefe_container_prepare_compaction",
        "scpefe_container_prepare_slot_change",
        "scpefe_container_prepare_lease_change",
        "scpefe_container_copy_candidate",
        "scpefe_container_acknowledge_save",
        "scpefe_container_resolve_save",
        "scpefe_library_version",
        "scpefe_assess_password_policy",
        "scpefe_revision_limits_default",
        "scpefe_snapshot_revision_decode",
        "scpefe_snapshot_revision_diagnostic_json",
        "scpefe_snapshot_revision_encode",
    };
    static const char *retired[] = {
        "scpefe_password_container_create",
        "scpefe_password_container_unlock",
        "scpefe_new_document_create",
        "scpefe_manual_save",
        "scpefe_regular_save",
        "scpefe_provisional_save_discard",
        "scpefe_merge_save",
        "scpefe_revised_merge_save",
        "scpefe_compact_document",
        "scpefe_migrate_document",
        "scpefe_editing_lease_update",
        "scpefe_password_container_add_invitation",
        "scpefe_password_container_claim_invitation",
        "scpefe_password_container_update_slot_permissions",
        "scpefe_password_container_remove_slot",
        "scpefe_password_container_reconcile_identity",
    };
    static const char *internal[] = {
        "ZxcvbnMatch",
        "ZxcvbnFreeInfo",
    };
    size_t index;
    if (argc != 2) return 2;
    library_handle library = open_library(argv[1]);
    if (library == NULL) {
        fprintf(stderr, "could not load shared library\n");
        return 3;
    }
    for (index = 0; index < sizeof(required) / sizeof(required[0]); ++index) {
        if (find_symbol(library, required[index]) == NULL) {
            fprintf(stderr, "missing public symbol: %s\n", required[index]);
            close_library(library);
            return 4;
        }
    }
    for (index = 0; index < sizeof(retired) / sizeof(retired[0]); ++index) {
        if (find_symbol(library, retired[index]) != NULL) {
            fprintf(stderr, "retired symbol is public: %s\n", retired[index]);
            close_library(library);
            return 6;
        }
    }
    for (index = 0; index < sizeof(internal) / sizeof(internal[0]); ++index) {
        if (find_symbol(library, internal[index]) != NULL) {
            fprintf(stderr, "internal symbol is public: %s\n", internal[index]);
            close_library(library);
            return 5;
        }
    }
    close_library(library);
    return 0;
}
