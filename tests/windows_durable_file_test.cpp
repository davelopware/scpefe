#include "durable_file.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

int main() {
    const auto directory = std::filesystem::temp_directory_path()
        / ("scpefe-durable-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(directory);
    assert(scpefe::host::DurableFile::supported(directory));
    const auto source = directory / "stage", destination = directory / "record";
    { std::ofstream out(destination, std::ios::binary); out << "old encrypted bytes"; }
    { std::ofstream out(source, std::ios::binary); out << "new encrypted bytes"; }
    scpefe::host::DurableFile::replace(source, destination);
    assert(!std::filesystem::exists(source));
    std::ifstream input(destination, std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    input.close(); assert(bytes == "new encrypted bytes");
    scpefe::host::DurableFile::flush(destination); // Idempotent durable confirmation.
    bool refused = false;
    try { scpefe::host::DurableFile::replace(directory / "missing", destination); }
    catch (...) { refused = true; }
    assert(refused);
    std::ifstream after(destination, std::ios::binary);
    assert(std::string(std::istreambuf_iterator<char>(after), std::istreambuf_iterator<char>()) == bytes);
    after.close(); std::filesystem::remove_all(directory);
}
