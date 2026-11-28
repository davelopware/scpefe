cmake_minimum_required(VERSION 3.20)

project(
    scpefe
    VERSION 0.1.0
    DESCRIPTION "Common core for the SCPEFE encrypted document editor"
    LANGUAGES C CXX
)

include(CTest)

option(SCPEFE_BUILD_NODE_ADDON "Build the Electron Node-API bridge" OFF)
option(SCPEFE_BUILD_ANDROID_FIXTURE_WRITER "Build the cross-platform Android smoke fixture producer" OFF)
option(SCPEFE_STATIC_DIAGNOSTIC "Link the Windows diagnostic with a static core, sodium and CRT" OFF)
if(SCPEFE_STATIC_DIAGNOSTIC AND (NOT WIN32 OR NOT MSVC OR EMSCRIPTEN))
    message(FATAL_ERROR "SCPEFE_STATIC_DIAGNOSTIC requires native Windows with MSVC")
endif()

set(SCPEFE_PORTABLE_FORMAT_SOURCES
    src/abi/revision_abi.cpp
    src/abi/history_abi.cpp
    src/format/blake2b.cpp
    src/format/cbor_reader.cpp
    src/format/cbor_writer.cpp
    src/format/clear_buffer_on_exit.cpp
    src/format/diagnostic_json_writer.cpp
    src/format/revision_limits.cpp
    src/format/revision_graph.cpp
    src/format/snapshot_revision.cpp
    src/format/text_validation.cpp
)

if(EMSCRIPTEN)
    # The WebAssembly target deliberately contains only platform-neutral format
    # code. Password, publication, lease, and host integration remain native.
    add_library(scpefe STATIC ${SCPEFE_PORTABLE_FORMAT_SOURCES})
else()
    find_library(SODIUM_LIBRARY NAMES sodium libsodium.so.23 REQUIRED)
    add_library(scpefe SHARED
        ${SCPEFE_PORTABLE_FORMAT_SOURCES}
        src/abi/password_policy_abi.cpp
        src/abi/context_abi.cpp
        src/abi/workflow_abi.cpp
        src/workflow/document_workflow.cpp
        src/abi/container_diagnostic_abi.cpp
        src/container/container.cpp
        src/container/container_state.cpp
        src/container/password_slots.cpp
        src/container/revised_v3_container.cpp
        src/container/unlocked_container_data.cpp
        src/core/context.cpp
        src/core/service_registry.cpp
        src/core/service_factory.cpp
        src/core/password_service.cpp
        src/core/encryption_service.cpp
        src/core/persistence_service.cpp
        src/core/history_service.cpp
        src/core/host_services.cpp
        src/document/merge_save.cpp
        src/security/password_strength.cpp
        third_party/zxcvbn-c/zxcvbn.c
    )
endif()
add_library(SCPEFE::scpefe ALIAS scpefe)

if(SCPEFE_BUILD_ANDROID_FIXTURE_WRITER)
    add_executable(scpefe_android_fixture_writer tests/android_fixture_writer.c)
    target_link_libraries(scpefe_android_fixture_writer PRIVATE SCPEFE::scpefe)
endif()

target_compile_features(scpefe PUBLIC cxx_std_20)
target_compile_definitions(scpefe
    PRIVATE
        SCPEFE_BUILDING_LIBRARY
        SCPEFE_VERSION_STRING="${PROJECT_VERSION}"
        SCPEFE_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
        SCPEFE_VERSION_MINOR=${PROJECT_VERSION_MINOR}
        SCPEFE_VERSION_PATCH=${PROJECT_VERSION_PATCH}
)
target_include_directories(scpefe
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/zxcvbn-c
)
if(NOT EMSCRIPTEN)
    target_link_libraries(scpefe PRIVATE ${SODIUM_LIBRARY})
    if(NOT MSVC)
        target_link_libraries(scpefe PRIVATE m)
    endif()
endif()

# Android embeds the same shared C ABI as desktop. JNI only owns byte arrays
# and opaque context handles; target access and publication belong to the host.
if(ANDROID)
    if(NOT SODIUM_INCLUDE_DIR OR NOT EXISTS "${SODIUM_INCLUDE_DIR}/sodium.h")
        message(FATAL_ERROR "Set SODIUM_INCLUDE_DIR to the Android libsodium headers")
    endif()
    target_sources(scpefe PRIVATE
        apps/android/native-smoke/native/native_core_jni.cpp
        apps/android/native-smoke/native/workflow_jni.cpp)
    target_include_directories(scpefe PRIVATE ${SODIUM_INCLUDE_DIR})
endif()
set_target_properties(scpefe PROPERTIES
    CXX_EXTENSIONS OFF
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
    VERSION ${PROJECT_VERSION}
    SOVERSION 0
)

if(SCPEFE_BUILD_NODE_ADDON)
    if(NOT NODE_API_INCLUDE_DIR)
        message(FATAL_ERROR "NODE_API_INCLUDE_DIR is required for the Node-API bridge")
    endif()
    add_library(scpefe_electron_native MODULE apps/windows/native/addon.cpp
        apps/windows/native/workflow_addon.cpp
        apps/windows/native/durable_file.cpp)
    target_compile_features(scpefe_electron_native PRIVATE cxx_std_20)
    target_include_directories(scpefe_electron_native PRIVATE ${NODE_API_INCLUDE_DIR})
    # The bridge scrubs temporary secrets and computes journal authentication
    # tags directly with libsodium, so Windows must link its import library too.
    target_link_libraries(scpefe_electron_native PRIVATE
        SCPEFE::scpefe
        ${SODIUM_LIBRARY}
    )
    if(WIN32)
        if(NOT NODE_API_LIBRARY)
            message(FATAL_ERROR "NODE_API_LIBRARY is required on Windows")
        endif()
        # Electron exports Node-API from its executable, which applications are
        # free to rename. Delay-load node.exe so the hook can bind those imports
        # to the actual host image instead of loading an unrelated system Node.
        target_sources(scpefe_electron_native PRIVATE
            apps/windows/native/win_delay_load_hook.cpp
        )
        target_link_libraries(scpefe_electron_native PRIVATE
            ${NODE_API_LIBRARY}
            delayimp
        )
        target_link_options(scpefe_electron_native PRIVATE "/DELAYLOAD:node.exe")
    endif()
    set_target_properties(scpefe_electron_native PROPERTIES
        PREFIX ""
        SUFFIX ".node"
        CXX_EXTENSIONS OFF
    )
    if(BUILD_TESTING)
        find_program(NODE_EXECUTABLE node REQUIRED)
        foreach(lifecycle_test IN ITEMS native-container-lifecycle
                native-document-service-lifecycle native-lease-workflows
                native-divergence-abi native-compaction-flow native-activity-flow
                native-v3-inspection native-merge-candidate native-workflow)
            # Node's Windows ESM test runner treats a raw C: test path as a URL
            # scheme. Resolve the relative entry point from the source root.
            add_test(
                NAME scpefe.${lifecycle_test}
                COMMAND ${NODE_EXECUTABLE}
                    --import ./apps/windows/scripts/register-frontend-typescript.mjs
                    --test --test-concurrency=1
                    ./apps/windows/test/${lifecycle_test}.test.ts
            )
            set_tests_properties(scpefe.${lifecycle_test} PROPERTIES
                ENVIRONMENT "SCPEFE_NATIVE_ADDON_PATH=$<TARGET_FILE:scpefe_electron_native>"
                WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
        endforeach()
    endif()
endif()

if(MSVC)
    target_compile_options(scpefe PRIVATE /W4 /permissive-)
else()
    target_compile_options(scpefe PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(EMSCRIPTEN)
    # Revision validation uses internal exceptions which are translated to the
    # stable C status enum at the ABI boundary.
    target_compile_options(scpefe PRIVATE -fexceptions)
endif()

if(NOT EMSCRIPTEN AND NOT ANDROID)
    add_executable(scpefe_diagnostic
        tools/scpefe_diagnostic.cpp
        tools/password_input.cpp
    )
    target_compile_features(scpefe_diagnostic PRIVATE cxx_std_20)
    if(SCPEFE_STATIC_DIAGNOSTIC)
        set(SODIUM_STATIC_LIBRARY "" CACHE FILEPATH "The /MT static libsodium library")
        if(NOT EXISTS "${SODIUM_STATIC_LIBRARY}")
            message(FATAL_ERROR "Set SODIUM_STATIC_LIBRARY to x64-windows-static/libs/libsodium.lib")
        endif()
        # Use exactly the shared core's implementation and public C ABI. The
        # shared target and Electron keep their existing runtime and linkage.
        get_target_property(SCPEFE_NATIVE_SOURCES scpefe SOURCES)
        add_library(scpefe_diagnostic_core STATIC ${SCPEFE_NATIVE_SOURCES})
        target_compile_features(scpefe_diagnostic_core PUBLIC cxx_std_20)
        target_compile_definitions(scpefe_diagnostic_core PUBLIC SCPEFE_STATIC_API
            PRIVATE $<TARGET_PROPERTY:scpefe,COMPILE_DEFINITIONS>)
        target_include_directories(scpefe_diagnostic_core
            PRIVATE $<TARGET_PROPERTY:scpefe,INCLUDE_DIRECTORIES>
            PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
        target_compile_options(scpefe_diagnostic_core PRIVATE /W4 /permissive-)
        target_link_libraries(scpefe_diagnostic_core PRIVATE "${SODIUM_STATIC_LIBRARY}" advapi32)
        set_target_properties(scpefe_diagnostic_core scpefe_diagnostic PROPERTIES
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
            CXX_EXTENSIONS OFF)
        target_link_libraries(scpefe_diagnostic PRIVATE scpefe_diagnostic_core)
    else()
        target_link_libraries(scpefe_diagnostic PRIVATE SCPEFE::scpefe)
    endif()

    # Read maintained notices at configure time, rather than copying licence
    # prose into C++ or depending on files beside the executable at runtime.
    find_file(SCPEFE_SODIUM_LICENSE_FILE NAMES copyright LICENSE LICENSE.txt
        HINTS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/libsodium"
        PATHS /usr/share/doc/libsodium23 /usr/local/share/doc/libsodium
        DOC "Licence notice supplied with the linked libsodium installation"
        NO_DEFAULT_PATH REQUIRED)
    set(SCPEFE_DIAGNOSTIC_LICENSES "SCPEFE\n=======\n")
    foreach(SCPEFE_NOTICE IN ITEMS "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
            "${SCPEFE_SODIUM_LICENSE_FILE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/zxcvbn-c/LICENSE.txt")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SCPEFE_NOTICE}")
        file(READ "${SCPEFE_NOTICE}" SCPEFE_NOTICE_TEXT)
        string(APPEND SCPEFE_DIAGNOSTIC_LICENSES "${SCPEFE_NOTICE_TEXT}")
        if(SCPEFE_NOTICE STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
            string(APPEND SCPEFE_DIAGNOSTIC_LICENSES "\nlibsodium\n=========\n")
        elseif(SCPEFE_NOTICE STREQUAL "${SCPEFE_SODIUM_LICENSE_FILE}")
            string(APPEND SCPEFE_DIAGNOSTIC_LICENSES "\nzxcvbn-c\n========\n")
        endif()
    endforeach()
    # A byte array avoids MSVC's per-string and concatenated-string size limits
    # while retaining the complete notices (including non-ASCII characters).
    string(REPLACE "\r\n" "\n" SCPEFE_DIAGNOSTIC_LICENSES "${SCPEFE_DIAGNOSTIC_LICENSES}")
    string(HEX "${SCPEFE_DIAGNOSTIC_LICENSES}" SCPEFE_DIAGNOSTIC_LICENSE_BYTES)
    string(REGEX REPLACE "(..)" "0x\\1,\n" SCPEFE_DIAGNOSTIC_LICENSE_BYTES "${SCPEFE_DIAGNOSTIC_LICENSE_BYTES}")
    configure_file(tools/diagnostic_licenses.cpp.in
        generated/diagnostic_licenses.cpp @ONLY)
    target_sources(scpefe_diagnostic PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated/diagnostic_licenses.cpp)
    target_include_directories(scpefe_diagnostic PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    set_target_properties(scpefe_diagnostic PROPERTIES
        CXX_EXTENSIONS OFF
        OUTPUT_NAME scpefe-diagnostic
    )
endif()

if(BUILD_TESTING AND NOT ANDROID)
    if(EMSCRIPTEN)
        set(SCPEFE_CONFORMANCE_TARGET scpefe_wasm_conformance)
        set(SCPEFE_CONFORMANCE_ROOT /)
    else()
        set(SCPEFE_CONFORMANCE_TARGET scpefe_native_conformance)
        set(SCPEFE_CONFORMANCE_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
    endif()
    add_executable(${SCPEFE_CONFORMANCE_TARGET}
        tests/snapshot_conformance_test.c
    )
    target_link_libraries(${SCPEFE_CONFORMANCE_TARGET} PRIVATE SCPEFE::scpefe)
    add_executable(scpefe_revision_graph_conformance
        tests/revision_graph_conformance_test.c)
    target_link_libraries(scpefe_revision_graph_conformance PRIVATE SCPEFE::scpefe)

    if(EMSCRIPTEN)
        target_link_options(${SCPEFE_CONFORMANCE_TARGET} PRIVATE
            "--embed-file"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors/draft-v1@/tests/vectors/draft-v1"
            "-sNO_DISABLE_EXCEPTION_CATCHING"
        )
        target_link_options(scpefe_revision_graph_conformance PRIVATE
            "--embed-file"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors/draft-v3@/tests/vectors/draft-v3"
            "-sNO_DISABLE_EXCEPTION_CATCHING")
        add_test(
            NAME scpefe.wasm-format-conformance
            COMMAND ${SCPEFE_CONFORMANCE_TARGET} "${SCPEFE_CONFORMANCE_ROOT}"
        )
        add_test(NAME scpefe.wasm-revision-graph-conformance
            COMMAND scpefe_revision_graph_conformance "${SCPEFE_CONFORMANCE_ROOT}")
    else()
        add_executable(scpefe_context_test tests/context_test.c)
        add_executable(scpefe_workflow_test tests/workflow_test.cpp)
        target_compile_features(scpefe_workflow_test PRIVATE cxx_std_20)
        target_link_libraries(scpefe_workflow_test PRIVATE SCPEFE::scpefe)
        add_test(NAME scpefe.workflow-contract COMMAND scpefe_workflow_test)
        add_executable(scpefe_workflow_source_compatibility_test tests/workflow_source_compatibility_test.c)
        target_link_libraries(scpefe_workflow_source_compatibility_test PRIVATE SCPEFE::scpefe)
        add_test(NAME scpefe.workflow-source-compatibility COMMAND scpefe_workflow_source_compatibility_test)
        if(WIN32)
            add_executable(scpefe_windows_bounded_runner tools/windows_bounded_runner.cpp)
            target_compile_features(scpefe_windows_bounded_runner PRIVATE cxx_std_20)
            target_link_libraries(scpefe_windows_bounded_runner PRIVATE psapi)
            add_executable(scpefe_windows_durable_file_test tests/windows_durable_file_test.cpp
                apps/windows/native/durable_file.cpp)
            target_compile_features(scpefe_windows_durable_file_test PRIVATE cxx_std_20)
            target_include_directories(scpefe_windows_durable_file_test PRIVATE apps/windows/native)
            add_test(NAME scpefe.windows-durable-private-exchange COMMAND scpefe_windows_durable_file_test)
        endif()
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        if(WIN32)
            add_test(NAME scpefe.windows-bounded-runner
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_bounded_runner_test.py
                    $<TARGET_FILE:scpefe_windows_bounded_runner>)
            set_tests_properties(scpefe.windows-bounded-runner PROPERTIES TIMEOUT 60)
        endif()
        add_test(NAME scpefe.windows-diagnostic-preview-policy
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/windows_diagnostic_preview_test.py)
        set_tests_properties(scpefe.windows-diagnostic-preview-policy PROPERTIES
            TIMEOUT 30 ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
        add_test(NAME scpefe.diagnostic-licenses
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/diagnostic_licenses_test.py
                $<TARGET_FILE:scpefe_diagnostic> ${CMAKE_CURRENT_SOURCE_DIR} "${SCPEFE_SODIUM_LICENSE_FILE}")
        add_test(NAME scpefe.container-diagnostic
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/container_diagnostic_test.py
                $<TARGET_FILE:scpefe_diagnostic> ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_FILE:scpefe>)
        set_tests_properties(scpefe.container-diagnostic PROPERTIES TIMEOUT 90)
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            add_library(scpefe_diagnostic_delegation SHARED tests/diagnostic_delegation.c)
            target_include_directories(scpefe_diagnostic_delegation PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR}/include)
            add_test(NAME scpefe.diagnostic-delegation
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/container_diagnostic_test.py
                    $<TARGET_FILE:scpefe_diagnostic> ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_FILE:scpefe>
                    $<TARGET_FILE:scpefe_diagnostic_delegation>)
            set_tests_properties(scpefe.diagnostic-delegation PROPERTIES TIMEOUT 15)
            add_library(scpefe_password_interrupt_race SHARED tests/password_interrupt_race.c)
            target_link_libraries(scpefe_password_interrupt_race PRIVATE ${CMAKE_DL_LIBS})
            add_test(NAME scpefe.password-prompt-interruption
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/container_diagnostic_test.py
                    $<TARGET_FILE:scpefe_diagnostic> ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_FILE:scpefe>
                    --interrupt-race $<TARGET_FILE:scpefe_password_interrupt_race>)
            set_tests_properties(scpefe.password-prompt-interruption PROPERTIES TIMEOUT 15)
        endif()
        target_link_libraries(scpefe_context_test PRIVATE SCPEFE::scpefe)

        add_executable(scpefe_lifecycle_abi_test tests/lifecycle_abi_test.c)
        target_link_libraries(scpefe_lifecycle_abi_test PRIVATE SCPEFE::scpefe)
        add_executable(scpefe_candidate_save_test tests/candidate_save_test.c)
        target_link_libraries(scpefe_candidate_save_test PRIVATE SCPEFE::scpefe)
        add_executable(scpefe_csv_content_abi_test tests/csv_content_abi_test.c)
        target_link_libraries(scpefe_csv_content_abi_test PRIVATE SCPEFE::scpefe)
        add_executable(scpefe_lease_candidate_abi_test tests/lease_candidate_abi_test.c)
        target_link_libraries(scpefe_lease_candidate_abi_test PRIVATE SCPEFE::scpefe)
        add_executable(scpefe_slot_candidate_abi_test tests/slot_candidate_abi_test.c)
        target_link_libraries(scpefe_slot_candidate_abi_test PRIVATE SCPEFE::scpefe)

        add_executable(scpefe_revised_v3_history_abi_test
            tests/revised_v3_history_abi_test.c)
        target_link_libraries(scpefe_revised_v3_history_abi_test PRIVATE SCPEFE::scpefe)
        add_executable(scpefe_revised_compaction_abi_test
            tests/revised_compaction_abi_test.c)
        target_link_libraries(scpefe_revised_compaction_abi_test PRIVATE SCPEFE::scpefe)
        add_executable(scpefe_activity_abi_test tests/activity_abi_test.c)
        target_link_libraries(scpefe_activity_abi_test PRIVATE SCPEFE::scpefe)

        add_executable(scpefe_revision_test tests/revision_test.c)
        target_link_libraries(scpefe_revision_test PRIVATE SCPEFE::scpefe)

        add_executable(scpefe_diagnostic_json_writer_test
            tests/diagnostic_json_writer_test.cpp
            src/format/diagnostic_json_writer.cpp)
        target_compile_features(scpefe_diagnostic_json_writer_test PRIVATE cxx_std_20)
        target_include_directories(scpefe_diagnostic_json_writer_test PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src)

        set(SCPEFE_REVISION_OWNERSHIP_SOURCES ${SCPEFE_PORTABLE_FORMAT_SOURCES})
        list(REMOVE_ITEM SCPEFE_REVISION_OWNERSHIP_SOURCES src/abi/revision_abi.cpp)
        list(REMOVE_ITEM SCPEFE_REVISION_OWNERSHIP_SOURCES src/abi/history_abi.cpp)
        add_executable(scpefe_revision_ownership_test
            tests/revision_ownership_test.cpp
            ${SCPEFE_REVISION_OWNERSHIP_SOURCES})
        target_compile_features(scpefe_revision_ownership_test PRIVATE cxx_std_20)
        target_include_directories(scpefe_revision_ownership_test PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/src)

        add_executable(scpefe_managed_slot_ownership_test
            tests/managed_slot_ownership_test.cpp)
        target_compile_features(scpefe_managed_slot_ownership_test PRIVATE cxx_std_20)
        target_link_libraries(scpefe_managed_slot_ownership_test PRIVATE SCPEFE::scpefe)

        add_executable(scpefe_export_surface_test tests/export_surface_test.c)
        target_link_libraries(scpefe_export_surface_test PRIVATE ${CMAKE_DL_LIBS})

        add_test(NAME scpefe.context-isolation COMMAND scpefe_context_test)
        add_test(NAME scpefe.lifecycle-abi COMMAND scpefe_lifecycle_abi_test)
        add_test(NAME scpefe.candidate-save COMMAND scpefe_candidate_save_test
            "${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME scpefe.csv-content-abi COMMAND scpefe_csv_content_abi_test)
        add_test(NAME scpefe.lease-candidate-abi COMMAND scpefe_lease_candidate_abi_test
            "${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME scpefe.slot-candidate-abi COMMAND scpefe_slot_candidate_abi_test)
        add_test(NAME scpefe.revised-v3-history-abi
            COMMAND scpefe_revised_v3_history_abi_test "${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME scpefe.revised-compaction-abi
            COMMAND scpefe_revised_compaction_abi_test)
        add_test(NAME scpefe.activity-abi COMMAND scpefe_activity_abi_test)
        add_test(
            NAME scpefe.export-surface
            COMMAND scpefe_export_surface_test $<TARGET_FILE:scpefe>
        )
        add_test(
            NAME scpefe.native-format-conformance
            COMMAND ${SCPEFE_CONFORMANCE_TARGET} "${SCPEFE_CONFORMANCE_ROOT}"
        )
        add_test(NAME scpefe.native-revision-graph-conformance
            COMMAND scpefe_revision_graph_conformance "${SCPEFE_CONFORMANCE_ROOT}")
        add_test(
            NAME scpefe.revision-round-trip
            COMMAND scpefe_revision_test
                "${CMAKE_CURRENT_BINARY_DIR}/snapshot-revision-v1.cbor"
        )
        add_test(NAME scpefe.revision-ownership
            COMMAND scpefe_revision_ownership_test)
        add_test(NAME scpefe.diagnostic-json-writer
            COMMAND scpefe_diagnostic_json_writer_test)
        add_test(NAME scpefe.managed-slot-ownership
            COMMAND scpefe_managed_slot_ownership_test)
        add_test(
            NAME scpefe.diagnostic-revision
            COMMAND scpefe_diagnostic revision
                "${CMAKE_CURRENT_BINARY_DIR}/snapshot-revision-v1.cbor"
        )
        add_test(
            NAME scpefe.diagnostic-revision-content
            COMMAND scpefe_diagnostic revision
                "${CMAKE_CURRENT_BINARY_DIR}/snapshot-revision-v1.cbor"
                --include-content
        )
        add_test(NAME scpefe.diagnostic-health COMMAND scpefe_diagnostic health)
        set_tests_properties(scpefe.diagnostic-health PROPERTIES
            PASS_REGULAR_EXPRESSION
                "\"host_monotonic_time_ms\": 424242"
        )
        set_tests_properties(scpefe.diagnostic-revision PROPERTIES
            DEPENDS scpefe.revision-round-trip
            PASS_REGULAR_EXPRESSION "\"slot_identity_name\": \"Ada Lovelace\""
            FAIL_REGULAR_EXPRESSION "\"content\":"
        )
        set_tests_properties(scpefe.diagnostic-revision-content PROPERTIES
            DEPENDS scpefe.revision-round-trip
            PASS_REGULAR_EXPRESSION "\"content\": \"first line\\\\nsecond line\""
        )
    endif()
endif()
