#include <hbn/platform/shared_memory.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>
#include <hbn/plugin/sandbox_snapshot.hpp>

#include <windows.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <memory>
#include <string_view>
#include <vector>

namespace {

class MappedSharedMemory final : public hbn::platform::ISharedMemory {
  public:
    MappedSharedMemory(HANDLE mapping, void* view, std::size_t bytes)
        : mapping_(mapping), view_(view), size_(bytes) {}
    ~MappedSharedMemory() override { close(); }

    hbn::Result<void> create(const hbn::platform::SharedMemoryDesc&) override {
        return hbn::Result<void>::failure("read-only snapshot mapping");
    }

    hbn::Result<void> open(std::string_view, std::size_t, bool) override {
        return hbn::Result<void>::failure("read-only snapshot mapping");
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
        if (view_ != nullptr) {
            UnmapViewOfFile(view_);
            view_ = nullptr;
        }
        if (mapping_ != nullptr) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
        }
        size_ = 0;
    }

  private:
    HANDLE mapping_ = nullptr;
    void* view_ = nullptr;
    std::size_t size_ = 0;
};

std::unique_ptr<MappedSharedMemory> openSnapshot() {
    wchar_t name[512]{};
    const DWORD nameLength = GetEnvironmentVariableW(L"HBN_SNAPSHOT_SHM", name, 512);
    wchar_t sizeText[64]{};
    const DWORD sizeLength = GetEnvironmentVariableW(L"HBN_SNAPSHOT_BYTES", sizeText, 64);
    if (nameLength == 0 || nameLength >= 512 || sizeLength == 0 || sizeLength >= 64) {
        return nullptr;
    }

    wchar_t* end = nullptr;
    const auto bytes = static_cast<std::size_t>(wcstoull(sizeText, &end, 10));
    if (end == sizeText || *end != L'\0' || bytes == 0) {
        return nullptr;
    }

    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, name);
    if (mapping == nullptr) {
        return nullptr;
    }
    void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, bytes);
    if (view == nullptr) {
        CloseHandle(mapping);
        return nullptr;
    }
    return std::make_unique<MappedSharedMemory>(mapping, view, bytes);
}

bool readExact(HANDLE handle, void* data, DWORD size) {
    auto* output = static_cast<std::byte*>(data);
    DWORD offset = 0;
    while (offset < size) {
        DWORD read = 0;
        if (ReadFile(handle, output + offset, size - offset, &read, nullptr) == FALSE ||
            read == 0) {
            return false;
        }
        offset += read;
    }
    return true;
}

bool writeAll(HANDLE handle, const std::vector<std::byte>& bytes) {
    DWORD offset = 0;
    while (offset < bytes.size()) {
        DWORD written = 0;
        if (WriteFile(handle, bytes.data() + offset, static_cast<DWORD>(bytes.size() - offset),
                      &written, nullptr) == FALSE ||
            written == 0) {
            return false;
        }
        offset += written;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    bool ignoreStop = false;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--ignore-stop") {
            ignoreStop = true;
        }
    }
    wchar_t pipeName[512]{};
    const DWORD pipeNameLength = GetEnvironmentVariableW(L"HBN_CHILD_PIPE", pipeName, 512);
    HANDLE namedPipe = INVALID_HANDLE_VALUE;
    if (pipeNameLength > 0 && pipeNameLength < 512) {
        namedPipe = CreateFileW(pipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                0, nullptr);
        if (namedPipe == INVALID_HANDLE_VALUE) {
            return 8;
        }
    }

    const HANDLE input =
        namedPipe != INVALID_HANDLE_VALUE ? namedPipe : GetStdHandle(STD_INPUT_HANDLE);
    const HANDLE output =
        namedPipe != INVALID_HANDLE_VALUE ? namedPipe : GetStdHandle(STD_OUTPUT_HANDLE);
    if (input == nullptr || output == nullptr) {
        return 2;
    }

    std::unique_ptr<MappedSharedMemory> snapshotMemory;
    std::vector<std::byte> snapshot;
    bool hasSnapshot = false;
    wchar_t snapshotName[512]{};
    if (GetEnvironmentVariableW(L"HBN_SNAPSHOT_SHM", snapshotName, 512) > 0) {
        snapshotMemory = openSnapshot();
        if (snapshotMemory == nullptr) {
            return 9;
        }
        const auto* header = reinterpret_cast<const hbn::plugin::sandbox::SandboxSnapshotHeader*>(
            snapshotMemory->bytes().data());
        if (header->magic != hbn::plugin::sandbox::kSandboxSnapshotMagic ||
            header->version != hbn::plugin::sandbox::kSandboxSnapshotVersion) {
            return 9;
        }
        hbn::plugin::sandbox::SandboxSnapshotReader reader(*snapshotMemory, header->slotBytes);
        auto read = reader.read();
        if (!read.hasValue()) {
            return 9;
        }
        snapshot = std::move(read.value());
        hasSnapshot = true;
    }

    std::array<std::byte,
               hbn::plugin::sandbox::kIpcHeaderBytes + hbn::plugin::sandbox::kSandboxHelloBytes>
        requestBytes{};
    if (!readExact(input, requestBytes.data(), static_cast<DWORD>(requestBytes.size()))) {
        return 3;
    }

    const auto decoded = hbn::plugin::sandbox::decodeFrame(requestBytes);
    if (!decoded.hasValue() ||
        decoded.value().frame.header.type != hbn::plugin::sandbox::IpcMessageType::Hello ||
        decoded.value().frame.payload.size() != hbn::plugin::sandbox::kSandboxHelloBytes) {
        return 4;
    }

    auto hello = hbn::plugin::sandbox::decodeSandboxHello(decoded.value().frame.payload);
    if (!hello.hasValue()) {
        return 5;
    }
    hello.value().processId = GetCurrentProcessId();
    if (hasSnapshot) {
        hello.value().pluginHash = hbn::fnv1a64(std::span<const std::byte>(snapshot));
    }

    const auto payload = hbn::plugin::sandbox::encodeSandboxHello(hello.value());
    if (!payload.hasValue()) {
        return 6;
    }
    const auto frame = hbn::plugin::sandbox::encodeFrame(
        hbn::plugin::sandbox::IpcMessageType::Hello, decoded.value().frame.header.sequence, 0,
        std::span<const std::byte>(payload.value().data(), payload.value().size()));
    if (!frame.hasValue() || !writeAll(output, frame.value())) {
        return 7;
    }
    if (ignoreStop) {
        for (;;) {
            Sleep(1000);
        }
    }
    return 0;
}
