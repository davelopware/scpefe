// Hosted-Windows alternative prepared for explicit user approval. This is not
// equivalent to a systemd scope: swap cannot be disabled and threads are sampled.
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <unordered_set>
#include <vector>

namespace {
constexpr SIZE_T hard_memory = 1024ull * 1024 * 1024;
constexpr SIZE_T soft_memory = 768ull * 1024 * 1024;
constexpr DWORD max_tasks = 256;

std::wstring quote(const std::wstring &value) {
    std::wstring result = L"\""; size_t slashes = 0;
    for (wchar_t c : value) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'\"') result.append(slashes * 2 + 1, L'\\');
        else result.append(slashes, L'\\');
        slashes = 0; result += c;
    }
    result.append(slashes * 2, L'\\'); result += L'\"'; return result;
}
bool sample(HANDLE job, DWORD &threads, SIZE_T &rss) {
    std::vector<unsigned char> storage(sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) + max_tasks * sizeof(ULONG_PTR));
    auto *ids = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST *>(storage.data());
    if (!QueryInformationJobObject(job, JobObjectBasicProcessIdList, ids,
            static_cast<DWORD>(storage.size()), nullptr)) return false;
    std::unordered_set<DWORD> active;
    for (DWORD i = 0; i < ids->NumberOfProcessIdsInList; ++i) active.insert(static_cast<DWORD>(ids->ProcessIdList[i]));
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W process{}; process.dwSize = sizeof(process); threads = 0; rss = 0;
    bool success = true;
    if (!Process32FirstW(snapshot, &process)) success = false;
    else do {
        if (!active.contains(process.th32ProcessID)) continue;
        threads += process.cntThreads;
        HANDLE handle = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, process.th32ProcessID);
        if (!handle) {
            if (GetLastError() != ERROR_INVALID_PARAMETER) success = false;
            continue;
        }
        PROCESS_MEMORY_COUNTERS counters{};
        if (GetProcessMemoryInfo(handle, &counters, sizeof(counters))) rss += counters.WorkingSetSize;
        // A process can exit between enumeration and this query. Job-wide commit
        // limits remain enforced independently of this sampled RSS measurement.
        CloseHandle(handle);
    } while (Process32NextW(snapshot, &process));
    CloseHandle(snapshot); return success;
}
int probe(const std::wstring &kind) {
    if (kind == L"success") return 0;
    if (kind == L"failure") return 17;
    if (kind == L"memory") {
        if (!VirtualAlloc(nullptr, 800ull * 1024 * 1024, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) return 99;
        Sleep(INFINITE);
    }
    if (kind == L"threads") {
        std::vector<HANDLE> threads;
        for (DWORD i = 0; i < 270; ++i) {
            HANDLE thread = CreateThread(nullptr, 64 * 1024,
                [](void *) -> DWORD { Sleep(INFINITE); return 0; }, nullptr, 0, nullptr);
            if (!thread) return 98;
            threads.push_back(thread);
        }
        Sleep(INFINITE);
    }
    if (kind == L"descendant") {
        wchar_t executable[32768]{}; GetModuleFileNameW(nullptr, executable, 32768);
        std::wstring command = quote(executable) + L" --native-probe hang";
        STARTUPINFOW startup{}; startup.cb = sizeof(startup); PROCESS_INFORMATION child{};
        if (!CreateProcessW(executable, command.data(), nullptr, nullptr, FALSE, 0,
                nullptr, nullptr, &startup, &child)) return 97;
        CloseHandle(child.hThread); CloseHandle(child.hProcess); return 0;
    }
    if (kind == L"hang") Sleep(INFINITE);
    return 96;
}
}

int wmain(int argc, wchar_t **argv) {
    if (argc == 3 && std::wstring(argv[1]) == L"--native-probe") return probe(argv[2]);
    if (argc < 5 || std::wstring(argv[1]) != L"--timeout-ms" || std::wstring(argv[3]) != L"--") {
        std::fputs("usage: windows-bounded-runner --timeout-ms N -- executable [args]\n", stderr); return 2;
    }
    wchar_t *end = nullptr; const auto timeout = std::wcstoul(argv[2], &end, 10);
    if (!end || *end || timeout < 50 || timeout > 600000) return 2;
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1);
    if (!job || !port) { if (job) CloseHandle(job); if (port) CloseHandle(port); return 125; }
    PROCESS_INFORMATION child{};
    auto stop = [&](int code) {
        if (child.hProcess) { TerminateJobObject(job, code); WaitForSingleObject(child.hProcess, 2000); }
        if (child.hThread) CloseHandle(child.hThread);
        if (child.hProcess) CloseHandle(child.hProcess);
        CloseHandle(port); CloseHandle(job); return code;
    };
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION hard{};
    hard.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_JOB_MEMORY
        | JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    hard.BasicLimitInformation.ActiveProcessLimit = max_tasks; hard.JobMemoryLimit = hard_memory;
    JOBOBJECT_NOTIFICATION_LIMIT_INFORMATION soft{};
    soft.LimitFlags = JOB_OBJECT_LIMIT_JOB_MEMORY; soft.JobMemoryLimit = soft_memory;
    JOBOBJECT_ASSOCIATE_COMPLETION_PORT associate{};
    associate.CompletionKey = job; associate.CompletionPort = port;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &hard, sizeof(hard))
        || !SetInformationJobObject(job, JobObjectAssociateCompletionPortInformation, &associate, sizeof(associate))
        || !SetInformationJobObject(job, JobObjectNotificationLimitInformation, &soft, sizeof(soft))) return stop(125);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION confirmed{}; JOBOBJECT_NOTIFICATION_LIMIT_INFORMATION confirmed_soft{};
    if (!QueryInformationJobObject(job, JobObjectExtendedLimitInformation, &confirmed, sizeof(confirmed), nullptr)
        || !QueryInformationJobObject(job, JobObjectNotificationLimitInformation, &confirmed_soft, sizeof(confirmed_soft), nullptr)
        || confirmed.JobMemoryLimit != hard_memory || confirmed.BasicLimitInformation.ActiveProcessLimit != max_tasks
        || (confirmed.BasicLimitInformation.LimitFlags & hard.BasicLimitInformation.LimitFlags) != hard.BasicLimitInformation.LimitFlags
        || confirmed_soft.JobMemoryLimit != soft_memory || confirmed_soft.LimitFlags != soft.LimitFlags) return stop(125);
    std::wstring command;
    for (int i = 4; i < argc; ++i) { if (i > 4) command += L' '; command += quote(argv[i]); }
    STARTUPINFOW startup{}; startup.cb = sizeof(startup); startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE); startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    const auto started = std::chrono::steady_clock::now();
    if (!CreateProcessW(argv[4], command.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED,
            nullptr, nullptr, &startup, &child)) return stop(125);
    if (!AssignProcessToJobObject(job, child.hProcess)) {
        // Never resume an uncontained root, even when hosted runner nesting refuses.
        TerminateProcess(child.hProcess, 125); return stop(125);
    }
    if (ResumeThread(child.hThread) == static_cast<DWORD>(-1)) return stop(125);
    CloseHandle(child.hThread); child.hThread = nullptr;
    int verdict = 0; const char *reason = "completed"; SIZE_T peak_rss = 0; DWORD peak_threads = 0;
    JOBOBJECT_BASIC_ACCOUNTING_INFORMATION accounting{};
    for (;;) {
        DWORD message = 0; ULONG_PTR key = 0; LPOVERLAPPED overlapped = nullptr;
        const bool received = GetQueuedCompletionStatus(port, &message, &key, &overlapped, 50) != 0;
        if (!received && GetLastError() != WAIT_TIMEOUT) { verdict = 125; reason = "monitor-failed"; break; }
        if (received && (message == JOB_OBJECT_MSG_NOTIFICATION_LIMIT || message == JOB_OBJECT_MSG_JOB_MEMORY_LIMIT
                || message == JOB_OBJECT_MSG_ACTIVE_PROCESS_LIMIT || message == JOB_OBJECT_MSG_PROCESS_MEMORY_LIMIT)) {
            verdict = 125; reason = "resource-limit"; break;
        }
        if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &accounting, sizeof(accounting), nullptr)
            || !QueryInformationJobObject(job, JobObjectExtendedLimitInformation, &confirmed, sizeof(confirmed), nullptr)) {
            verdict = 125; reason = "measurement-failed"; break;
        }
        DWORD threads = 0; SIZE_T rss = 0;
        if (!sample(job, threads, rss)) { verdict = 125; reason = "measurement-failed"; break; }
        peak_rss = std::max(peak_rss, rss); peak_threads = std::max(peak_threads, threads);
        if (threads > max_tasks) { verdict = 126; reason = "sampled-thread-limit"; break; }
        if (confirmed.PeakJobMemoryUsed > soft_memory) { verdict = 125; reason = "memory-threshold"; break; }
        if (!accounting.ActiveProcesses) break;
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        if (elapsed >= timeout) { verdict = 124; reason = "timeout"; break; }
    }
    if (verdict) TerminateJobObject(job, verdict);
    else { DWORD exit = 0; if (!GetExitCodeProcess(child.hProcess, &exit) || exit == STILL_ACTIVE) verdict = 125;
        else verdict = static_cast<int>(exit); }
    // Drain all descendants, including ones whose parent already exited.
    const auto drain_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    do {
        if (!QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &accounting, sizeof(accounting), nullptr)) return stop(125);
        if (!accounting.ActiveProcesses) break;
        Sleep(10);
    } while (std::chrono::steady_clock::now() < drain_deadline);
    if (accounting.ActiveProcesses) { verdict = 125; reason = "drain-failed"; }
    if (!QueryInformationJobObject(job, JobObjectExtendedLimitInformation, &confirmed, sizeof(confirmed), nullptr)) return stop(125);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    std::fprintf(stderr, "{\"runner\":\"windows-job\",\"elapsed_ms\":%lld,\"peak_job_commit_bytes\":%llu,"
        "\"peak_sampled_rss_bytes\":%llu,\"peak_sampled_threads\":%lu,\"active_processes_after_drain\":%lu,"
        "\"hard_commit_bytes\":1073741824,\"soft_commit_bytes\":805306368,\"hard_processes\":256,"
        "\"thread_limit\":\"sampled-50ms\",\"swap_limit\":\"unsupported\",\"swap_count\":\"unsupported\","
        "\"exit\":%d,\"reason\":\"%s\"}\n", static_cast<long long>(elapsed),
        static_cast<unsigned long long>(confirmed.PeakJobMemoryUsed), static_cast<unsigned long long>(peak_rss),
        static_cast<unsigned long>(peak_threads), static_cast<unsigned long>(accounting.ActiveProcesses), verdict, reason);
    return stop(verdict);
}
