#include <windows.h>

#include <hbn/core/assert.hpp>
#include <hbn/plugin/sandbox_command_wire.hpp>
#include <hbn/plugin/sandbox_event_wire.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <span>
#include <string_view>
#include <vector>

namespace hbn::detail {

void assertionFailed(const char*, const char*, int, const char*, std::string_view) noexcept {
    std::abort();
}

} // namespace hbn::detail

namespace {

bool readExact(HANDLE pipe, std::byte* data, std::size_t bytes) {
    std::size_t offset = 0;
    while (offset < bytes) {
        DWORD read = 0;
        const DWORD remaining = static_cast<DWORD>(bytes - offset);
        if (ReadFile(pipe, data + offset, remaining, &read, nullptr) == FALSE || read == 0) {
            return false;
        }
        offset += read;
    }
    return true;
}

bool writeExact(HANDLE pipe, std::span<const std::byte> bytes) {
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        DWORD written = 0;
        const DWORD remaining = static_cast<DWORD>(bytes.size() - offset);
        if (WriteFile(pipe, bytes.data() + offset, remaining, &written, nullptr) == FALSE ||
            written == 0) {
            return false;
        }
        offset += written;
    }
    return true;
}

} // namespace

int main() {
    wchar_t pipeName[512]{};
    const DWORD pipeNameLength = GetEnvironmentVariableW(L"HBN_CHILD_PIPE", pipeName, 512);
    if (pipeNameLength == 0 || pipeNameLength >= 512) {
        return 20;
    }

    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 5000; ++attempt) {
        pipe = CreateFileW(pipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0,
                           nullptr);
        if (pipe != INVALID_HANDLE_VALUE) {
            break;
        }
        if (GetLastError() != ERROR_PIPE_BUSY) {
            return 21;
        }
        Sleep(1);
    }
    if (pipe == INVALID_HANDLE_VALUE) {
        return 21;
    }

    std::array<std::byte, hbn::plugin::sandbox::kIpcHeaderBytes> header{};
    if (!readExact(pipe, header.data(), header.size())) {
        CloseHandle(pipe);
        return 22;
    }
    const std::uint32_t payloadBytes = hbn::plugin::sandbox::detail::readU32(header.data() + 20);
    if (payloadBytes > hbn::plugin::sandbox::kIpcMaxPayloadBytes) {
        CloseHandle(pipe);
        return 23;
    }
    std::vector<std::byte> encoded(header.size() + payloadBytes);
    std::copy(header.begin(), header.end(), encoded.begin());
    if (payloadBytes > 0 && !readExact(pipe, encoded.data() + header.size(), payloadBytes)) {
        CloseHandle(pipe);
        return 24;
    }

    const hbn::Result<hbn::plugin::sandbox::IpcDecodedFrame> decoded =
        hbn::plugin::sandbox::decodeFrame(std::span<const std::byte>(encoded));
    if (!decoded.hasValue() ||
        decoded.value().frame.header.type != hbn::plugin::sandbox::IpcMessageType::Command) {
        CloseHandle(pipe);
        return 25;
    }

    const hbn::plugin::sandbox::IpcFrame& command = decoded.value().frame;
    if (!hbn::plugin::sandbox::decodeSandboxCommand(command.payload).hasValue()) {
        CloseHandle(pipe);
        return 25;
    }
    const hbn::plugin::sandbox::SandboxCommandAck ack{
        command.header.sequence, hbn::plugin::sandbox::SandboxCommandStatus::Ok, 0, 0};
    const hbn::Result<std::vector<std::byte>> ackPayload =
        hbn::plugin::sandbox::encodeSandboxCommandAck(ack);
    if (!ackPayload.hasValue()) {
        CloseHandle(pipe);
        return 26;
    }
    const hbn::Result<std::vector<std::byte>> ackFrame = hbn::plugin::sandbox::encodeFrame(
        hbn::plugin::sandbox::IpcMessageType::Ack, command.header.sequence + 1, 0,
        std::span<const std::byte>(ackPayload.value()));
    const hbn::plugin::sandbox::SandboxLogEvent log{hbn::plugin::sandbox::SandboxLogLevel::Info,
                                                    "sandbox", "hbn-log"};
    const hbn::plugin::sandbox::SandboxHeartbeatEvent heartbeat{42, 7};
    const hbn::Result<std::vector<std::byte>> logFrame =
        hbn::plugin::sandbox::encodeSandboxEventFrame(log, command.header.sequence + 2, 0);
    const hbn::Result<std::vector<std::byte>> heartbeatFrame =
        hbn::plugin::sandbox::encodeSandboxEventFrame(heartbeat, command.header.sequence + 3, 0);
    if (!ackFrame.hasValue() || !logFrame.hasValue() || !heartbeatFrame.hasValue()) {
        CloseHandle(pipe);
        return 26;
    }
    std::vector<std::byte> stream;
    stream.reserve(ackFrame.value().size() + logFrame.value().size() +
                   heartbeatFrame.value().size());
    stream.insert(stream.end(), ackFrame.value().begin(), ackFrame.value().end());
    stream.insert(stream.end(), logFrame.value().begin(), logFrame.value().end());
    stream.insert(stream.end(), heartbeatFrame.value().begin(), heartbeatFrame.value().end());
    if (!writeExact(pipe, std::span<const std::byte>(stream))) {
        CloseHandle(pipe);
        return 26;
    }
    CloseHandle(pipe);
    return 0;
}
