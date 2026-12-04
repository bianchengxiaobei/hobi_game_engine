#include <hbn/plugin/sandbox_host_process.hpp>

#include "utf8_path.hpp"

#include <hbn/platform/shared_memory.hpp>
#include <hbn/plugin/abi.h>
#include <hbn/plugin/plugin_library_cache.hpp>
#include <hbn/plugin/sandbox_asset_bridge.hpp>
#include <hbn/plugin/sandbox_command_wire.hpp>
#include <hbn/plugin/sandbox_component_snapshot.hpp>
#include <hbn/plugin/sandbox_event_wire.hpp>
#include <hbn/plugin/sandbox_ipc.hpp>
#include <hbn/plugin/sandbox_path.hpp>
#include <hbn/plugin/sandbox_snapshot.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace hbn::plugin::sandbox {

Result<SandboxHostProcessOptions>
parseSandboxHostProcessArgs(std::span<const std::string_view> arguments) {
    bool sawPlugin = false;
    std::string pluginPath;
    std::vector<std::string> allowedPluginRoots;
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        if (arguments[index] == "--plugin") {
            if (sawPlugin || index + 1 >= arguments.size() || arguments[index + 1].empty()) {
                return Result<SandboxHostProcessOptions>::failure(
                    "sandbox host requires exactly one --plugin path");
            }
            sawPlugin = true;
            pluginPath = std::string(arguments[++index]);
            continue;
        }
        if (arguments[index] == "--plugin-root") {
            if (index + 1 >= arguments.size() || arguments[index + 1].empty()) {
                return Result<SandboxHostProcessOptions>::failure(
                    "sandbox host requires a non-empty --plugin-root path");
            }
            allowedPluginRoots.emplace_back(arguments[++index]);
            continue;
        }
        return Result<SandboxHostProcessOptions>::failure(
            "sandbox host has an unsupported argument");
    }
    if (!sawPlugin) {
        return Result<SandboxHostProcessOptions>::failure("sandbox host requires a --plugin path");
    }
    return Result<SandboxHostProcessOptions>::success(
        SandboxHostProcessOptions{std::move(pluginPath), std::move(allowedPluginRoots)});
}

} // namespace hbn::plugin::sandbox

#if defined(_WIN32)

namespace {

using hbn::plugin::sandbox::IpcFrame;
using hbn::plugin::sandbox::IpcMessageType;

class PipeChannel {
  public:
    ~PipeChannel() {
        if (pipe_ != INVALID_HANDLE_VALUE) {
            CloseHandle(pipe_);
        }
    }

    bool connect() {
        wchar_t name[512]{};
        const DWORD length = GetEnvironmentVariableW(L"HBN_CHILD_PIPE", name, 512);
        if (length == 0 || length >= 512) {
            return false;
        }
        for (int attempt = 0; attempt < 5000; ++attempt) {
            pipe_ = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0,
                                nullptr);
            if (pipe_ != INVALID_HANDLE_VALUE) {
                return true;
            }
            if (GetLastError() != ERROR_PIPE_BUSY) {
                return false;
            }
            Sleep(1);
        }
        return false;
    }

    bool writeFrame(IpcMessageType type, std::span<const std::byte> payload,
                    std::uint32_t flags = 0) {
        const auto encoded =
            hbn::plugin::sandbox::encodeFrame(type, nextSequence_++, flags, payload);
        return encoded.hasValue() && writeAll(encoded.value());
    }

    bool writeEvent(const hbn::plugin::sandbox::SandboxEvent& event) {
        const auto encoded =
            hbn::plugin::sandbox::encodeSandboxEventFrame(event, nextSequence_++, 0);
        return encoded.hasValue() && writeAll(encoded.value());
    }

    bool readFrame(IpcFrame& output) {
        for (;;) {
            const auto next = decoder_.next();
            if (!next.hasValue()) {
                return false;
            }
            if (next.value().has_value()) {
                output = std::move(next.value()->frame);
                return true;
            }
            std::array<std::byte, 4096> chunk{};
            DWORD read = 0;
            if (ReadFile(pipe_, chunk.data(), static_cast<DWORD>(chunk.size()), &read, nullptr) ==
                    FALSE ||
                read == 0) {
                return false;
            }
            if (!decoder_.append(std::span<const std::byte>(chunk.data(), read)).hasValue()) {
                return false;
            }
        }
    }

    bool requestCommand(const hbn::plugin::sandbox::SandboxCommand& command, std::uint32_t& status,
                        std::uint64_t& entity) {
        const auto payload = hbn::plugin::sandbox::encodeSandboxCommand(command);
        const std::uint64_t commandSequence = nextSequence_;
        if (!payload.hasValue() || !writeFrame(IpcMessageType::Command, payload.value())) {
            return false;
        }
        for (;;) {
            IpcFrame frame;
            if (!readFrame(frame)) {
                return false;
            }
            if (frame.header.type != IpcMessageType::Ack) {
                continue;
            }
            const auto ack = hbn::plugin::sandbox::decodeSandboxCommandAck(frame.payload);
            if (!ack.hasValue() || ack.value().commandSequence != commandSequence) {
                return false;
            }
            status = static_cast<std::uint32_t>(ack.value().status);
            entity = ack.value().entity;
            return true;
        }
    }

    std::uint64_t nextSequence() const noexcept { return nextSequence_; }

  private:
    bool writeAll(std::span<const std::byte> bytes) {
        std::size_t offset = 0;
        while (offset < bytes.size()) {
            DWORD written = 0;
            const DWORD remaining = static_cast<DWORD>(bytes.size() - offset);
            if (WriteFile(pipe_, bytes.data() + offset, remaining, &written, nullptr) == FALSE ||
                written == 0) {
                return false;
            }
            offset += written;
        }
        return true;
    }

    HANDLE pipe_ = INVALID_HANDLE_VALUE;
    hbn::plugin::sandbox::IpcFrameStreamDecoder decoder_;
    std::uint64_t nextSequence_ = 1;
};

struct HostContext {
    PipeChannel* channel = nullptr;
    std::map<std::uint64_t, std::uint32_t> componentSizes;
    std::map<std::pair<std::uint64_t, std::uint64_t>, std::vector<std::byte>> components;
    std::vector<HbnSystemDesc> systems;

    bool command(const hbn::plugin::sandbox::SandboxCommand& value, std::uint64_t& entity) {
        std::uint32_t status = 0;
        if (!channel->requestCommand(value, status, entity)) {
            return false;
        }
        return status == static_cast<std::uint32_t>(hbn::plugin::sandbox::SandboxCommandStatus::Ok);
    }

    bool add(const std::uint64_t entity, const std::uint64_t typeId,
             const std::vector<std::byte>& payload, bool set) {
        const auto sizeIt = componentSizes.find(typeId);
        if (sizeIt == componentSizes.end() || payload.size() != sizeIt->second) {
            return false;
        }
        hbn::plugin::sandbox::SandboxCommand value;
        value.kind = set ? hbn::plugin::sandbox::SandboxCommandKind::SetComponent
                         : hbn::plugin::sandbox::SandboxCommandKind::AddComponent;
        value.entity = entity;
        value.typeId = typeId;
        value.payload = payload;
        std::uint64_t ignored = 0;
        if (!command(value, ignored)) {
            return false;
        }
        components[std::pair{entity, typeId}] = payload;
        return true;
    }
};

struct SnapshotMapping {
    std::unique_ptr<hbn::platform::ISharedMemory> memory;
    std::size_t slotBytes = 0;
};

HostContext* g_logContext = nullptr;
constexpr std::size_t kSandboxHostMaxComponentTypes = 4096;
constexpr std::size_t kSandboxHostMaxSystems = 1024;

std::uint64_t registerComponentType(void* host, const HbnComponentDesc* desc) {
    if (host == nullptr || desc == nullptr || desc->struct_size < sizeof(HbnComponentDesc) ||
        desc->type_id == 0 || desc->size == 0 ||
        desc->size > hbn::plugin::sandbox::kSandboxComponentSnapshotMaxBytes ||
        desc->alignment == 0 || (desc->alignment & (desc->alignment - 1)) != 0 ||
        desc->alignment > desc->size) {
        return 0;
    }
    auto* context = static_cast<HostContext*>(host);
    if (!context->componentSizes.contains(desc->type_id) &&
        context->componentSizes.size() >= kSandboxHostMaxComponentTypes) {
        return 0;
    }
    context->componentSizes[desc->type_id] = desc->size;
    return desc->type_id;
}

HbnEntity createEntity(void* host) {
    if (host == nullptr) {
        return 0;
    }
    hbn::plugin::sandbox::SandboxCommand command;
    command.kind = hbn::plugin::sandbox::SandboxCommandKind::CreateEntity;
    std::uint64_t entity = 0;
    return static_cast<HostContext*>(host)->command(command, entity) ? entity : 0;
}

void destroyEntity(void* host, HbnEntity entity) {
    if (host == nullptr || entity == 0) {
        return;
    }
    auto* context = static_cast<HostContext*>(host);
    hbn::plugin::sandbox::SandboxCommand command;
    command.kind = hbn::plugin::sandbox::SandboxCommandKind::DestroyEntity;
    command.entity = entity;
    std::uint64_t ignored = 0;
    if (context->command(command, ignored)) {
        for (auto it = context->components.begin(); it != context->components.end();) {
            if (it->first.first == entity) {
                it = context->components.erase(it);
            } else {
                ++it;
            }
        }
    }
}

void* getComponent(void* host, HbnEntity entity, std::uint64_t typeId) {
    if (host == nullptr) {
        return nullptr;
    }
    auto* context = static_cast<HostContext*>(host);
    const auto it = context->components.find(std::pair{entity, typeId});
    return it == context->components.end() ? nullptr : it->second.data();
}

std::int32_t addComponent(void* host, HbnEntity entity, std::uint64_t typeId, const void* data) {
    if (host == nullptr || entity == 0 || data == nullptr) {
        return -1;
    }
    auto* context = static_cast<HostContext*>(host);
    const auto sizeIt = context->componentSizes.find(typeId);
    if (sizeIt == context->componentSizes.end()) {
        return -1;
    }
    const auto* bytes = static_cast<const std::byte*>(data);
    const std::vector<std::byte> payload(bytes, bytes + sizeIt->second);
    return context->add(entity, typeId, payload, false) ? 0 : -1;
}

void removeComponent(void* host, HbnEntity entity, std::uint64_t typeId) {
    if (host == nullptr || entity == 0) {
        return;
    }
    auto* context = static_cast<HostContext*>(host);
    hbn::plugin::sandbox::SandboxCommand command;
    command.kind = hbn::plugin::sandbox::SandboxCommandKind::RemoveComponent;
    command.entity = entity;
    command.typeId = typeId;
    std::uint64_t ignored = 0;
    if (context->command(command, ignored)) {
        context->components.erase(std::pair{entity, typeId});
    }
}

void registerSystem(void* host, const HbnSystemDesc* desc) {
    if (host == nullptr || desc == nullptr || desc->update == nullptr ||
        desc->struct_size < sizeof(HbnSystemDesc)) {
        return;
    }
    auto* context = static_cast<HostContext*>(host);
    if (context->systems.size() >= kSandboxHostMaxSystems) {
        return;
    }
    context->systems.push_back(*desc);
}

void logMessage(std::int32_t level, const char* category, const char* message) {
    if (g_logContext == nullptr || g_logContext->channel == nullptr) {
        return;
    }
    hbn::plugin::sandbox::SandboxLogLevel logLevel = hbn::plugin::sandbox::SandboxLogLevel::Info;
    if (level <= 0) {
        logLevel = hbn::plugin::sandbox::SandboxLogLevel::Trace;
    } else if (level == 1) {
        logLevel = hbn::plugin::sandbox::SandboxLogLevel::Debug;
    } else if (level == 3) {
        logLevel = hbn::plugin::sandbox::SandboxLogLevel::Warn;
    } else if (level == 4) {
        logLevel = hbn::plugin::sandbox::SandboxLogLevel::Error;
    } else if (level >= 5) {
        logLevel = hbn::plugin::sandbox::SandboxLogLevel::Fatal;
    }
    hbn::plugin::sandbox::SandboxLogEvent event{
        logLevel, category == nullptr ? std::string() : std::string(category),
        message == nullptr ? std::string() : std::string(message)};
    g_logContext->channel->writeEvent(event);
}

HbnAsset loadAsset(void* host, const char* location) {
    if (host == nullptr || location == nullptr || *location == '\0') {
        return 0;
    }
    std::size_t length = 0;
    while (location[length] != '\0' &&
           length <= hbn::plugin::sandbox::kSandboxAssetMaxLocationBytes) {
        ++length;
    }
    if (length == 0 || length > hbn::plugin::sandbox::kSandboxAssetMaxLocationBytes) {
        return 0;
    }
    hbn::plugin::sandbox::SandboxCommand command;
    command.kind = hbn::plugin::sandbox::SandboxCommandKind::LoadAsset;
    command.payload.resize(length);
    std::memcpy(command.payload.data(), location, length);
    std::uint64_t asset = 0;
    return static_cast<HostContext*>(host)->command(command, asset) ? asset : 0;
}

void releaseAsset(void* host, HbnAsset asset) {
    if (host == nullptr || asset == 0) {
        return;
    }
    hbn::plugin::sandbox::SandboxCommand command;
    command.kind = hbn::plugin::sandbox::SandboxCommandKind::ReleaseAsset;
    command.entity = asset;
    std::uint64_t ignored = 0;
    (void)static_cast<HostContext*>(host)->command(command, ignored);
}

std::uint64_t registerAssetType(void* host, const HbnAssetTypeDesc* desc) {
    if (host == nullptr || desc == nullptr || desc->struct_size < sizeof(HbnAssetTypeDesc) ||
        desc->name == nullptr || *desc->name == '\0') {
        return 0;
    }
    const std::string_view name(desc->name);
    const std::string_view extension = desc->extension != nullptr ? desc->extension : "";
    const auto payload = hbn::plugin::sandbox::encodeSandboxAssetTypeRequest(name, extension);
    if (!payload.hasValue()) {
        return 0;
    }
    hbn::plugin::sandbox::SandboxCommand command;
    command.kind = hbn::plugin::sandbox::SandboxCommandKind::RegisterAssetType;
    command.payload = payload.value();
    std::uint64_t typeId = 0;
    return static_cast<HostContext*>(host)->command(command, typeId) ? typeId : 0;
}

std::string wideToUtf8(const wchar_t* text) {
    if (text == nullptr) {
        return {};
    }
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 1) {
        return {};
    }
    std::string output(static_cast<std::size_t>(bytes - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, output.data(), bytes, nullptr, nullptr);
    return output;
}

bool configureDllSearch(const std::string& pluginPath,
                        const std::vector<std::string>& allowedPluginRoots) {
    if (SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32 |
                                 LOAD_LIBRARY_SEARCH_APPLICATION_DIR |
                                 LOAD_LIBRARY_SEARCH_USER_DIRS) == FALSE) {
        return false;
    }
    const std::filesystem::path absolute = hbn::plugin::utf8::fromString(pluginPath);
    if (absolute.parent_path().empty()) {
        return false;
    }
    std::vector<std::filesystem::path> directories;
    directories.push_back(absolute.parent_path());
    for (const std::string& root : allowedPluginRoots) {
        const std::filesystem::path directory = hbn::plugin::utf8::fromString(root);
        if (std::find(directories.begin(), directories.end(), directory) == directories.end()) {
            directories.push_back(directory);
        }
    }
    for (const std::filesystem::path& directory : directories) {
        if (AddDllDirectory(directory.c_str()) == nullptr) {
            return false;
        }
    }
    return true;
}

std::unique_ptr<SnapshotMapping> openSnapshot(const wchar_t* nameVariable,
                                              const wchar_t* sizeVariable, bool writable) {
    wchar_t name[512]{};
    wchar_t sizeText[64]{};
    const DWORD nameLength = GetEnvironmentVariableW(nameVariable, name, 512);
    const DWORD sizeLength = GetEnvironmentVariableW(sizeVariable, sizeText, 64);
    if (nameLength == 0 && sizeLength == 0) {
        return nullptr;
    }
    if (nameLength == 0 || nameLength >= 512 || sizeLength == 0 || sizeLength >= 64) {
        return nullptr;
    }

    wchar_t* end = nullptr;
    const auto bytes = static_cast<std::size_t>(wcstoull(sizeText, &end, 10));
    if (end == sizeText || *end != L'\0' ||
        bytes <= sizeof(hbn::plugin::sandbox::SandboxSnapshotHeader)) {
        return nullptr;
    }
    const std::size_t slotBytes = (bytes - sizeof(hbn::plugin::sandbox::SandboxSnapshotHeader)) / 2;
    if (slotBytes == 0) {
        return nullptr;
    }

    auto mapping = std::make_unique<SnapshotMapping>();
    mapping->memory = hbn::platform::createSharedMemory();
    if (mapping->memory == nullptr ||
        !mapping->memory->open(wideToUtf8(name), bytes, writable).hasValue()) {
        return nullptr;
    }
    mapping->slotBytes = slotBytes;
    return mapping;
}

bool applyInputSnapshot(HostContext& context, const SnapshotMapping& input) {
    hbn::plugin::sandbox::SandboxSnapshotReader reader(*input.memory, input.slotBytes);
    const auto bytes = reader.read();
    if (!bytes.hasValue()) {
        return false;
    }
    const auto decoded = hbn::plugin::sandbox::decodeSandboxComponentSnapshot(bytes.value());
    if (!decoded.hasValue()) {
        return false;
    }

    std::map<std::pair<std::uint64_t, std::uint64_t>, std::vector<std::byte>> components;
    for (const auto& state : decoded.value()) {
        const auto sizeIt = context.componentSizes.find(state.typeId);
        if (sizeIt == context.componentSizes.end() || state.data.size() != sizeIt->second) {
            return false;
        }
        if (!components.emplace(std::pair{state.entity, state.typeId}, state.data).second) {
            return false;
        }
    }
    context.components = std::move(components);
    return true;
}

bool writeResultSnapshot(const HostContext& context,
                         hbn::plugin::sandbox::SandboxSnapshotWriter& writer) {
    std::vector<hbn::plugin::sandbox::SandboxComponentState> states;
    states.reserve(context.components.size());
    for (const auto& [key, data] : context.components) {
        states.push_back({key.first, key.second, data});
    }
    const auto encoded = hbn::plugin::sandbox::encodeSandboxComponentSnapshot(states);
    return encoded.hasValue() && writer.write(encoded.value()).hasValue();
}

} // namespace

int hbn::plugin::sandbox::runSandboxHostProcess(const SandboxHostProcessOptions& options) {
    if (options.pluginPath.empty()) {
        return 20;
    }
    const auto validatedPath =
        hbn::plugin::sandbox::canonicalizeSandboxPluginPath(options.pluginPath);
    if (!validatedPath.hasValue()) {
        return 18;
    }
    const std::string& path = validatedPath.value();
    std::vector<std::string> allowedRoots;
    allowedRoots.reserve(options.allowedPluginRoots.size());
    for (const std::string& rootText : options.allowedPluginRoots) {
        const auto root = hbn::plugin::sandbox::canonicalizeSandboxDirectory(rootText);
        if (!root.hasValue()) {
            return 17;
        }
        allowedRoots.push_back(root.value());
    }
    if (!allowedRoots.empty() &&
        !hbn::plugin::sandbox::isSandboxPathWithinRoots(path, allowedRoots)) {
        return 17;
    }
    if (!configureDllSearch(path, allowedRoots)) {
        return 19;
    }

    PipeChannel channel;
    if (!channel.connect()) {
        return 21;
    }

    const auto inputSnapshot = openSnapshot(L"HBN_SNAPSHOT_SHM", L"HBN_SNAPSHOT_BYTES", false);
    const auto resultSnapshot =
        openSnapshot(L"HBN_CHILD_SNAPSHOT_SHM", L"HBN_CHILD_SNAPSHOT_BYTES", true);
    std::unique_ptr<hbn::plugin::sandbox::SandboxSnapshotWriter> resultWriter;
    if (resultSnapshot != nullptr) {
        resultWriter = std::make_unique<hbn::plugin::sandbox::SandboxSnapshotWriter>(
            *resultSnapshot->memory, resultSnapshot->slotBytes);
        if (!resultWriter->initialize().hasValue()) {
            return 29;
        }
    }

    IpcFrame helloRequest;
    if (!channel.readFrame(helloRequest) || helloRequest.header.type != IpcMessageType::Hello) {
        return 22;
    }
    const auto hello = hbn::plugin::sandbox::decodeSandboxHello(helloRequest.payload);
    if (!hello.hasValue()) {
        return 23;
    }
    auto response = hello.value();
    response.processId = GetCurrentProcessId();
    const auto responsePayload = hbn::plugin::sandbox::encodeSandboxHello(response);
    if (!responsePayload.hasValue() ||
        !channel.writeFrame(IpcMessageType::Hello, responsePayload.value())) {
        return 24;
    }

    const auto library = hbn::plugin::PluginLibraryCache::instance().acquire(path);
    if (!library.hasValue()) {
        hbn::plugin::sandbox::SandboxErrorEvent event{1, library.error()};
        channel.writeEvent(event);
        return 25;
    }
    const HbnPluginDescV1* desc = library.value()->descriptor();
    if (desc == nullptr || desc->attach == nullptr || desc->detach == nullptr ||
        desc->api_version != HBN_PLUGIN_ABI_VERSION) {
        hbn::plugin::sandbox::SandboxErrorEvent event{2, "plugin descriptor is invalid"};
        channel.writeEvent(event);
        return 26;
    }

    HostContext context;
    context.channel = &channel;
    HbnHostApiV1 api{};
    api.struct_size = sizeof(HbnHostApiV1);
    api.abi_version = HBN_HOST_API_VERSION;
    api.register_component_type = &registerComponentType;
    api.create_entity = &createEntity;
    api.destroy_entity = &destroyEntity;
    api.get_component = &getComponent;
    api.add_component = &addComponent;
    api.remove_component = &removeComponent;
    api.register_system = &registerSystem;
    api.log = &logMessage;
    api.load_asset = &loadAsset;
    api.release_asset = &releaseAsset;
    api.register_asset_type = &registerAssetType;

    g_logContext = &context;
    std::int32_t attachResult = 0;
    try {
        attachResult = desc->attach(&context, &api);
    } catch (...) {
        g_logContext = nullptr;
        channel.writeEvent(
            hbn::plugin::sandbox::SandboxErrorEvent{3, "plugin attach threw an exception"});
        return 27;
    }
    if (attachResult != 0) {
        g_logContext = nullptr;
        hbn::plugin::sandbox::SandboxErrorEvent event{3, "plugin attach failed"};
        channel.writeEvent(event);
        return 27;
    }
    channel.writeEvent(hbn::plugin::sandbox::SandboxLogEvent{
        hbn::plugin::sandbox::SandboxLogLevel::Info, "sandbox", "plugin attached"});

    for (;;) {
        IpcFrame frame;
        if (!channel.readFrame(frame)) {
            break;
        }
        if (frame.header.type == IpcMessageType::BeginFrame) {
            float dt = 0.0f;
            if (frame.payload.size() >= sizeof(dt)) {
                std::memcpy(&dt, frame.payload.data(), sizeof(dt));
            }
            if (inputSnapshot != nullptr && !applyInputSnapshot(context, *inputSnapshot)) {
                channel.writeEvent(hbn::plugin::sandbox::SandboxErrorEvent{
                    4, "sandbox input snapshot is invalid"});
                g_logContext = nullptr;
                return 30;
            }
            try {
                for (const HbnSystemDesc& system : context.systems) {
                    system.update(system.user_data, dt);
                }
            } catch (...) {
                channel.writeEvent(
                    hbn::plugin::sandbox::SandboxErrorEvent{6, "plugin system threw an exception"});
                g_logContext = nullptr;
                return 32;
            }
            if (resultWriter != nullptr && !writeResultSnapshot(context, *resultWriter)) {
                channel.writeEvent(hbn::plugin::sandbox::SandboxErrorEvent{
                    5, "sandbox result snapshot is invalid"});
                g_logContext = nullptr;
                return 31;
            }
            channel.writeEvent(hbn::plugin::sandbox::SandboxHeartbeatEvent{
                static_cast<std::uint64_t>(GetTickCount64()), frame.header.sequence});
        } else if (frame.header.type == IpcMessageType::Stop) {
            try {
                desc->detach(&context);
            } catch (...) {
                g_logContext = nullptr;
                channel.writeEvent(
                    hbn::plugin::sandbox::SandboxErrorEvent{7, "plugin detach threw an exception"});
                return 33;
            }
            g_logContext = nullptr;
            channel.writeEvent(hbn::plugin::sandbox::SandboxStopEvent{0, "plugin detached"});
            return 0;
        }
    }
    g_logContext = nullptr;
    return 28;
}

#else

int hbn::plugin::sandbox::runSandboxHostProcess(const SandboxHostProcessOptions& options) {
    (void)options;
    return 10;
}

#endif

namespace hbn::plugin::sandbox {

int runSandboxHostProcessCommandLine(std::span<const std::string_view> arguments) {
    const Result<SandboxHostProcessOptions> options = parseSandboxHostProcessArgs(arguments);
    if (!options.hasValue()) {
        return 20;
    }
    return runSandboxHostProcess(options.value());
}

} // namespace hbn::plugin::sandbox
