#pragma once
#include <filesystem>

namespace scpefe::host {
/* Establishes namespace durability for a private same-directory NTFS exchange. */
class DurableFile {
public:
    /* Refuses nonlocal/non-NTFS storage; throws before mutation on unsupported media. */
    static bool supported(const std::filesystem::path &directory);
    /* Flushes source, performs write-through rename, then flushes destination metadata.
     * A thrown error after rename has unknown outcome; callers must retain recovery. */
    static void replace(const std::filesystem::path &source,
        const std::filesystem::path &destination);
    /* Reconfirms bytes and metadata durability of an idempotent completed exchange. */
    static void flush(const std::filesystem::path &path);
};
}
