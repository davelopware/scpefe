#include "durable_file.hpp"
#include <stdexcept>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <cwchar>
#endif

namespace scpefe::host {
bool DurableFile::supported(const std::filesystem::path &directory) {
#ifdef _WIN32
    wchar_t volume[MAX_PATH + 1]{}, filesystem[MAX_PATH + 1]{};
    return GetVolumePathNameW(directory.c_str(), volume, MAX_PATH)
        && GetDriveTypeW(volume) == DRIVE_FIXED
        && GetVolumeInformationW(volume, nullptr, 0, nullptr, nullptr, nullptr,
            filesystem, MAX_PATH)
        && std::wcscmp(filesystem, L"NTFS") == 0;
#else
    (void)directory; return false;
#endif
}
void DurableFile::flush(const std::filesystem::path &path) {
#ifdef _WIN32
    if (!supported(path.parent_path())) throw std::runtime_error("unsupported private durability");
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_WRITE_THROUGH, nullptr);
    if (handle == INVALID_HANDLE_VALUE) throw std::runtime_error("private flush unavailable");
    const bool ok = FlushFileBuffers(handle) != 0;
    const bool closed = CloseHandle(handle) != 0;
    if (!ok || !closed) throw std::runtime_error("private flush failed");
#else
    (void)path; throw std::runtime_error("unsupported private durability");
#endif
}
void DurableFile::replace(const std::filesystem::path &source,
        const std::filesystem::path &destination) {
    if (source.parent_path() != destination.parent_path()
        || !supported(destination.parent_path())) throw std::runtime_error("unsupported private durability");
#ifdef _WIN32
    flush(source);
    if (!MoveFileExW(source.c_str(), destination.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("private exchange failed");
    flush(destination);
#endif
}
}
