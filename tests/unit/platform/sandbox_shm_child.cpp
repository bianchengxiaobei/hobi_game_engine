#include <hbn/platform/shared_memory.hpp>
#include <hbn/plugin/sandbox_snapshot.hpp>

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <span>
#include <string_view>

namespace {

class MappedView final : public hbn::platform::ISharedMemory {
  public:
    MappedView(void* view, std::size_t bytes) : view_(view), size_(bytes) {}

    hbn::Result<void> create(const hbn::platform::SharedMemoryDesc&) override {
        return hbn::Result<void>::failure("snapshot mapping is already open");
    }
    hbn::Result<void> open(std::string_view, std::size_t, bool) override {
        return hbn::Result<void>::failure("snapshot mapping is already open");
    }
    std::span<std::byte> bytes() noexcept override {
        return std::span<std::byte>(static_cast<std::byte*>(view_), size_);
    }
    std::span<const std::byte> bytes() const noexcept override {
        return std::span<const std::byte>(static_cast<const std::byte*>(view_), size_);
    }
    std::size_t size() const noexcept override { return size_; }
    std::string_view name() const noexcept override { return {}; }
    void close() noexcept override {
        view_ = nullptr;
        size_ = 0;
    }

  private:
    void* view_ = nullptr;
    std::size_t size_ = 0;
};

std::uint64_t hashBytes(const std::byte* data, std::size_t size) {
    std::uint64_t hash = 14695981039346656037ull;
    for (std::size_t i = 0; i < size; ++i) {
        hash ^= static_cast<std::uint64_t>(data[i]);
        hash *= 1099511628211ull;
    }
    return hash;
}

} // namespace

int main() {
    wchar_t name[512]{};
    wchar_t sizeText[64]{};
    const DWORD nameLength = GetEnvironmentVariableW(L"HBN_SNAPSHOT_SHM", name, 512);
    const DWORD sizeLength = GetEnvironmentVariableW(L"HBN_SNAPSHOT_BYTES", sizeText, 64);
    if (nameLength == 0 || nameLength >= 512 || sizeLength == 0 || sizeLength >= 64) {
        return 20;
    }

    wchar_t* end = nullptr;
    const auto bytes = static_cast<std::size_t>(wcstoull(sizeText, &end, 10));
    if (end == sizeText || *end != L'\0' || bytes == 0) {
        return 21;
    }

    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    if (mapping == nullptr) {
        return 22;
    }
    const void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, bytes);
    if (view == nullptr) {
        CloseHandle(mapping);
        return 23;
    }

    const std::uint64_t hash = hashBytes(static_cast<const std::byte*>(view), bytes);
    UnmapViewOfFile(view);
    CloseHandle(mapping);

    wchar_t childName[512]{};
    wchar_t childSizeText[64]{};
    const DWORD childNameLength =
        GetEnvironmentVariableW(L"HBN_CHILD_SNAPSHOT_SHM", childName, 512);
    const DWORD childSizeLength =
        GetEnvironmentVariableW(L"HBN_CHILD_SNAPSHOT_BYTES", childSizeText, 64);
    if (childNameLength > 0 || childSizeLength > 0) {
        if (childNameLength == 0 || childNameLength >= 512 || childSizeLength == 0 ||
            childSizeLength >= 64) {
            return 34;
        }
        wchar_t* childEnd = nullptr;
        const auto childBytes = static_cast<std::size_t>(wcstoull(childSizeText, &childEnd, 10));
        if (childEnd == childSizeText || *childEnd != L'\0' ||
            childBytes <= sizeof(hbn::plugin::sandbox::SandboxSnapshotHeader)) {
            return 35;
        }
        HANDLE childMapping = OpenFileMappingW(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, childName);
        if (childMapping == nullptr) {
            return 36;
        }
        void* childView =
            MapViewOfFile(childMapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, childBytes);
        if (childView == nullptr) {
            CloseHandle(childMapping);
            return 37;
        }
        const std::size_t slotBytes =
            (childBytes - sizeof(hbn::plugin::sandbox::SandboxSnapshotHeader)) / 2;
        MappedView childMemory(childView, childBytes);
        hbn::plugin::sandbox::SandboxSnapshotWriter writer(childMemory, slotBytes);
        std::array<std::byte, sizeof(std::uint64_t)> result{};
        std::memcpy(result.data(), &hash, sizeof(hash));
        if (!writer.initialize().hasValue() ||
            !writer.write(std::span<const std::byte>(result.data(), result.size())).hasValue()) {
            UnmapViewOfFile(childView);
            CloseHandle(childMapping);
            return 38;
        }
        UnmapViewOfFile(childView);
        CloseHandle(childMapping);
    }
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE namedPipe = INVALID_HANDLE_VALUE;
    wchar_t pipeName[512]{};
    const DWORD pipeNameLength = GetEnvironmentVariableW(L"HBN_CHILD_PIPE", pipeName, 512);
    if (pipeNameLength == 0) {
        return 27;
    }
    if (pipeNameLength >= 512) {
        return 29;
    }
    if (pipeNameLength < 512) {
        for (int attempt = 0; attempt < 5000; ++attempt) {
            namedPipe = CreateFileW(pipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
            if (namedPipe != INVALID_HANDLE_VALUE) {
                break;
            }
            if (GetLastError() != ERROR_PIPE_BUSY) {
                return 26;
            }
            Sleep(1);
        }
        if (namedPipe == INVALID_HANDLE_VALUE) {
            return 26;
        }
        output = namedPipe;
    }
    if (output == nullptr) {
        return 24;
    }
    DWORD written = 0;
    const BOOL writeResult = WriteFile(output, &hash, sizeof(hash), &written, nullptr);
    if (writeResult == FALSE || written != sizeof(hash)) {
        if (namedPipe != INVALID_HANDLE_VALUE) {
            CloseHandle(namedPipe);
        }
        return 25;
    }
    if (namedPipe != INVALID_HANDLE_VALUE) {
        std::byte acknowledgement{};
        DWORD read = 0;
        if (ReadFile(namedPipe, &acknowledgement, 1, &read, nullptr) == FALSE || read != 1) {
            CloseHandle(namedPipe);
            return 28;
        }
        CloseHandle(namedPipe);
    }
    return 0;
}
