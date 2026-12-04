#include <hbn/plugin/sandbox_plugin_runtime.hpp>

#include "utf8_path.hpp"

#include <hbn/core/log.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/plugin/sandbox_component_snapshot.hpp>
#include <hbn/plugin/sandbox_hash.hpp>
#include <hbn/plugin/sandbox_path.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>

namespace hbn::plugin::sandbox {
namespace {

std::string uniqueSuffix() {
    static std::atomic<std::uint64_t> sequence{0};
    return std::to_string(sequence.fetch_add(1)) + "_" +
           std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
}

bool isReadTimeout(const std::string& error) {
    return error.find("timed out") != std::string::npos;
}

} // namespace

SandboxPluginRuntime::SandboxPluginRuntime() = default;

SandboxPluginRuntime::~SandboxPluginRuntime() { terminate(); }

Result<void> SandboxPluginRuntime::start(World& world, SandboxPluginRuntimeConfig config) {
    if (ready_ || controller_ != nullptr) {
        return Result<void>::failure("sandbox plugin runtime is already started");
    }
    restartCount_ = 0;
    if (config.hostExecutable.empty() || config.pluginPath.empty()) {
        return Result<void>::failure("sandbox plugin runtime requires a host and plugin path");
    }
    if (!config.networkCapabilities.empty() &&
        config.security != platform::ChildProcessSecurity::AppContainer) {
        return Result<void>::failure("sandbox network capabilities require AppContainer security");
    }
    if (config.snapshotSlotBytes == 0 ||
        config.snapshotSlotBytes > (UINT32_MAX - sizeof(SandboxSnapshotHeader)) / 2) {
        return Result<void>::failure("sandbox snapshot slot size is invalid");
    }

    const Result<std::string> hostPath = canonicalizeSandboxFilePath(config.hostExecutable);
    if (!hostPath.hasValue()) {
        return Result<void>::failure("sandbox host: " + hostPath.error());
    }
    const Result<std::string> pluginPath = canonicalizeSandboxPluginPath(config.pluginPath);
    if (!pluginPath.hasValue()) {
        return Result<void>::failure("sandbox plugin: " + pluginPath.error());
    }
    if (!config.expectedPluginSha256.empty()) {
        if (!isSha256Hex(config.expectedPluginSha256)) {
            return Result<void>::failure("sandbox plugin expected SHA-256 is invalid");
        }
        const Result<std::string> actualHash = sha256FileHex(utf8::fromString(pluginPath.value()));
        if (!actualHash.hasValue()) {
            return Result<void>::failure("sandbox plugin SHA-256: " + actualHash.error());
        }
        if (!sha256HexEquals(actualHash.value(), config.expectedPluginSha256)) {
            return Result<void>::failure("sandbox plugin SHA-256 mismatch");
        }
    }
    std::vector<std::string> pluginRoots;
    pluginRoots.reserve(config.allowedPluginRoots.size());
    for (const std::string& rootText : config.allowedPluginRoots) {
        const Result<std::string> root = canonicalizeSandboxDirectory(rootText);
        if (!root.hasValue()) {
            return Result<void>::failure("sandbox plugin root: " + root.error());
        }
        pluginRoots.push_back(root.value());
    }
    if (!pluginRoots.empty() && !isSandboxPathWithinRoots(pluginPath.value(), pluginRoots)) {
        return Result<void>::failure("sandbox plugin path is outside the allowed plugin roots");
    }

    config_ = std::move(config);
    config_.hostExecutable = hostPath.value();
    config_.pluginPath = pluginPath.value();
    config_.allowedPluginRoots = std::move(pluginRoots);
    pluginName_ = utf8::fromString(config_.pluginPath).stem().string();
    world_ = &world;
    lastError_.clear();

    assetBridge_ = std::make_unique<SandboxAssetBridge>(config_.assetBridge);
    if (!assetBridge_->initialize().hasValue()) {
        assetBridge_.reset();
        return Result<void>::failure("sandbox asset bridge is invalid");
    }
    applier_ = std::make_unique<SandboxWorldApplier>(world);
    for (const SandboxComponentBinding& binding : config_.componentBindings) {
        if (!applier_->addComponentBinding(binding)) {
            applier_.reset();
            assetBridge_->releaseAll();
            assetBridge_.reset();
            return Result<void>::failure("sandbox component binding is invalid");
        }
    }

    if (config_.appContainerName.empty() &&
        config_.security == platform::ChildProcessSecurity::AppContainer) {
        config_.appContainerName = "hbn-sandbox-" + uniqueSuffix();
    }

    const std::string suffix = uniqueSuffix();
    const std::string inputName = "Local\\hbn_sandbox_input_" + suffix;
    const std::string resultName = "Local\\hbn_sandbox_result_" + suffix;
    snapshotSlotBytes_ = config_.snapshotSlotBytes;
    const std::size_t snapshotBytes = sizeof(SandboxSnapshotHeader) + 2 * snapshotSlotBytes_;

    inputMemory_ = platform::createSharedMemory();
    resultMemory_ = platform::createSharedMemory();
    if (inputMemory_ == nullptr || resultMemory_ == nullptr) {
        fail("sandbox plugin runtime could not create shared memory");
        terminate();
        return Result<void>::failure(lastError_);
    }

    platform::SharedMemoryDesc inputDesc;
    inputDesc.name = inputName;
    inputDesc.bytes = snapshotBytes;
    if (config_.security == platform::ChildProcessSecurity::AppContainer) {
        inputDesc.appContainerName = config_.appContainerName;
    }
    platform::SharedMemoryDesc resultDesc = inputDesc;
    resultDesc.name = resultName;
    resultDesc.writable = true;
    if (!inputMemory_->create(inputDesc).hasValue() ||
        !resultMemory_->create(resultDesc).hasValue()) {
        fail("sandbox plugin runtime could not create shared memory");
        terminate();
        return Result<void>::failure(lastError_);
    }
    inputWriter_ = std::make_unique<SandboxSnapshotWriter>(*inputMemory_, snapshotSlotBytes_);
    resultReader_ = std::make_unique<SandboxSnapshotReader>(*resultMemory_, snapshotSlotBytes_);
    if (!inputWriter_->initialize().hasValue()) {
        fail("sandbox plugin runtime could not initialize the input snapshot");
        terminate();
        return Result<void>::failure(lastError_);
    }

    SandboxHostControllerConfig hostConfig;
    hostConfig.shutdownTimeoutMs = config_.stopTimeoutMs;
    hostConfig.pollSliceMs = 10;
    hostConfig.terminateWaitMs = 2000;
    hostConfig.session.handshake = true;
    hostConfig.session.expected.abiVersion = 1;
    hostConfig.session.expected.sessionId = 0x53414e44424f5831ull;
    hostConfig.session.expected.pluginHash = 0x31584f42444e4153ull;
    hostConfig.session.child.executable = config_.hostExecutable;
    hostConfig.session.child.arguments = "--plugin \"" + config_.pluginPath + "\"";
    for (const std::string& root : config_.allowedPluginRoots) {
        hostConfig.session.child.arguments += " --plugin-root \"" + root + "\"";
    }
    hostConfig.session.child.workingDirectory = config_.workingDirectory;
    hostConfig.session.child.transport = platform::ChildProcessTransport::NamedPipe;
    hostConfig.session.child.security = config_.security;
    hostConfig.session.child.appContainerName = config_.appContainerName;
    hostConfig.session.child.networkCapabilities = config_.networkCapabilities;
    hostConfig.session.child.sharedMemoryName = inputName;
    hostConfig.session.child.sharedMemoryBytes = snapshotBytes;
    hostConfig.session.child.childSharedMemoryName = resultName;
    hostConfig.session.child.childSharedMemoryBytes = snapshotBytes;

    controller_ =
        std::make_unique<SandboxHostController>([] { return platform::createChildProcess(); });
    const Result<void> started = controller_->start(hostConfig);
    if (!started.hasValue()) {
        fail(started.error());
        terminate();
        return Result<void>::failure(lastError_);
    }

    const Result<void> attached = pumpUntilReady();
    if (!attached.hasValue()) {
        const std::string error = attached.error();
        terminate();
        lastError_ = error;
        return Result<void>::failure(error);
    }
    ready_ = true;
    return Result<void>::success();
}

Result<void> SandboxPluginRuntime::restart() {
    if (world_ == nullptr || config_.hostExecutable.empty() || config_.pluginPath.empty()) {
        return Result<void>::failure("sandbox plugin runtime is not configured");
    }
    const Result<void> stopped = stop();
    if (!stopped.hasValue() && running()) {
        return stopped;
    }
    SandboxPluginRuntimeConfig config = config_;
    return start(*world_, std::move(config));
}

Result<void> SandboxPluginRuntime::beginFrame(float dt) {
    if (!ready_ || controller_ == nullptr || applier_ == nullptr || inputWriter_ == nullptr) {
        return Result<void>::failure("sandbox plugin runtime is not ready");
    }
    const std::vector<SandboxComponentState> states = applier_->captureSnapshot();
    const auto encoded = encodeSandboxComponentSnapshot(states);
    if (!encoded.hasValue() || !inputWriter_->write(encoded.value()).hasValue()) {
        fail("sandbox input snapshot could not be written");
        return Result<void>::failure(lastError_);
    }
    const Result<void> sent = controller_->beginFrame(dt);
    if (!sent.hasValue()) {
        return recoverFromCrash(sent.error());
    }
    const Result<void> ticked = pumpUntilHeartbeat();
    if (!ticked.hasValue()) {
        return recoverFromCrash(ticked.error());
    }
    return Result<void>::success();
}

Result<void> SandboxPluginRuntime::endFrame() { return Result<void>::success(); }

Result<void> SandboxPluginRuntime::stop() {
    if (controller_ == nullptr) {
        ready_ = false;
        if (assetBridge_ != nullptr) {
            assetBridge_->releaseAll();
        }
        releaseOwnedEntities();
        return Result<void>::success();
    }
    const SandboxCommandHandler handler = [this](const SandboxReceivedCommand& command) {
        return handleCommand(command);
    };
    const Result<void> stopped = controller_->stop(handler, config_.stopTimeoutMs);
    if (!stopped.hasValue()) {
        const std::string error = stopped.error();
        terminate();
        lastError_ = error;
        return Result<void>::failure(error);
    }
    if (assetBridge_ != nullptr) {
        assetBridge_->releaseAll();
    }
    releaseOwnedEntities();
    ready_ = false;
    controller_.reset();
    resetTransport();
    return Result<void>::success();
}

void SandboxPluginRuntime::terminate() noexcept {
    ready_ = false;
    if (controller_ != nullptr) {
        controller_->terminate();
        controller_.reset();
    }
    if (assetBridge_ != nullptr) {
        assetBridge_->releaseAll();
    }
    releaseOwnedEntities();
    resetTransport();
}

void SandboxPluginRuntime::releaseOwnedEntities() noexcept {
    if (applier_ == nullptr || world_ == nullptr) {
        return;
    }
    try {
        applier_->releaseOwnedEntities();
        world_->endFrame();
    } catch (...) {
    }
}

bool SandboxPluginRuntime::running() const noexcept {
    return controller_ != nullptr && controller_->running();
}

bool SandboxPluginRuntime::ownsEntity(std::uint64_t handle) const noexcept {
    return applier_ != nullptr && applier_->owns(handle);
}

std::uint32_t SandboxPluginRuntime::processId() const noexcept {
    return controller_ == nullptr ? 0 : controller_->processId();
}

SandboxHostState SandboxPluginRuntime::state() const noexcept {
    return controller_ == nullptr ? SandboxHostState::Stopped : controller_->state();
}

std::size_t SandboxPluginRuntime::assetCount() const noexcept {
    return assetBridge_ == nullptr ? 0 : assetBridge_->assetCount();
}

Result<void> SandboxPluginRuntime::pumpUntilReady() {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(config_.attachTimeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        const Result<SandboxIncoming> incoming = controller_->readIncoming(10);
        if (!incoming.hasValue()) {
            if (!controller_->running()) {
                return Result<void>::failure("sandbox plugin host exited during attach");
            }
            if (!isReadTimeout(incoming.error())) {
                return Result<void>::failure(incoming.error());
            }
            continue;
        }
        if (const auto* command = std::get_if<SandboxReceivedCommand>(&incoming.value())) {
            const Result<SandboxCommandOutcome> outcome = handleCommand(*command);
            if (!outcome.hasValue()) {
                return Result<void>::failure(outcome.error());
            }
            const Result<void> ack = controller_->sendAck(command->sequence, outcome.value().status,
                                                          outcome.value().entity);
            if (!ack.hasValue()) {
                return Result<void>::failure(ack.error());
            }
            continue;
        }
        const SandboxEvent& event = std::get<SandboxEvent>(incoming.value());
        if (const auto* error = std::get_if<SandboxErrorEvent>(&event)) {
            return Result<void>::failure(error->message);
        }
        if (std::holds_alternative<SandboxStopEvent>(event)) {
            return Result<void>::failure("sandbox plugin host stopped during attach");
        }
        if (const auto* log = std::get_if<SandboxLogEvent>(&event)) {
            if (config_.logSink) {
                config_.logSink(*log);
            }
            if (log->level == SandboxLogLevel::Error || log->level == SandboxLogLevel::Fatal) {
                lastError_ = log->message;
            }
            if (log->message == "plugin attached") {
                return Result<void>::success();
            }
        }
    }
    return Result<void>::failure("sandbox plugin host did not finish attaching");
}

Result<void> SandboxPluginRuntime::pumpUntilHeartbeat() {
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(config_.frameTimeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        const Result<SandboxIncoming> incoming = controller_->readIncoming(10);
        if (!incoming.hasValue()) {
            if (!controller_->running()) {
                return Result<void>::failure("sandbox plugin host exited during a frame");
            }
            if (!isReadTimeout(incoming.error())) {
                return Result<void>::failure(incoming.error());
            }
            continue;
        }
        if (const auto* command = std::get_if<SandboxReceivedCommand>(&incoming.value())) {
            const Result<SandboxCommandOutcome> outcome = handleCommand(*command);
            if (!outcome.hasValue()) {
                return Result<void>::failure(outcome.error());
            }
            const Result<void> ack = controller_->sendAck(command->sequence, outcome.value().status,
                                                          outcome.value().entity);
            if (!ack.hasValue()) {
                return Result<void>::failure(ack.error());
            }
            continue;
        }
        const SandboxEvent& event = std::get<SandboxEvent>(incoming.value());
        if (const auto* error = std::get_if<SandboxErrorEvent>(&event)) {
            return Result<void>::failure(error->message);
        }
        if (std::holds_alternative<SandboxStopEvent>(event)) {
            return Result<void>::failure("sandbox plugin host stopped during a frame");
        }
        if (const auto* log = std::get_if<SandboxLogEvent>(&event)) {
            if (config_.logSink) {
                config_.logSink(*log);
            }
            if (log->level == SandboxLogLevel::Error || log->level == SandboxLogLevel::Fatal) {
                lastError_ = log->message;
            }
            continue;
        }
        if (std::holds_alternative<SandboxHeartbeatEvent>(event)) {
            return readResultSnapshot();
        }
    }
    return Result<void>::failure("sandbox plugin host did not finish a frame");
}

Result<SandboxCommandOutcome>
SandboxPluginRuntime::handleCommand(const SandboxReceivedCommand& command) {
    if (isSandboxAssetCommandKind(command.command.kind)) {
        if (assetBridge_ == nullptr) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        return assetBridge_->handle(command);
    }
    if (applier_ == nullptr || world_ == nullptr) {
        return Result<SandboxCommandOutcome>::failure("sandbox plugin runtime is not initialized");
    }
    if (!applier_->enqueue(command.command).hasValue()) {
        return Result<SandboxCommandOutcome>::success(
            SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
    }
    const SandboxApplyResult applied = applier_->applyPending();
    world_->endFrame();
    SandboxCommandOutcome outcome;
    if (!applied.created.empty()) {
        outcome.entity = applied.created.back().handle;
    }
    return Result<SandboxCommandOutcome>::success(outcome);
}

Result<void> SandboxPluginRuntime::readResultSnapshot() {
    if (resultReader_ == nullptr || applier_ == nullptr || world_ == nullptr) {
        return Result<void>::failure("sandbox result snapshot is unavailable");
    }
    const Result<std::vector<std::byte>> bytes = resultReader_->read();
    if (!bytes.hasValue()) {
        return Result<void>::failure(bytes.error());
    }
    const Result<std::vector<SandboxComponentState>> states =
        decodeSandboxComponentSnapshot(bytes.value());
    if (!states.hasValue()) {
        return Result<void>::failure(states.error());
    }
    const Result<void> applied = applier_->applySnapshot(states.value());
    if (!applied.hasValue()) {
        return applied;
    }
    world_->endFrame();
    return Result<void>::success();
}

Result<void> SandboxPluginRuntime::recoverFromCrash(std::string error) {
    fail(error);
    terminate();
    if (config_.autoRestartAttempts == 0 || restartCount_ >= config_.autoRestartAttempts) {
        return Result<void>::failure(error);
    }
    const Result<void> restarted = restart();
    if (!restarted.hasValue()) {
        return Result<void>::failure(error + "; auto restart failed: " + restarted.error());
    }
    ++restartCount_;
    lastError_.clear();
    return Result<void>::success();
}

void SandboxPluginRuntime::fail(std::string message) { lastError_ = std::move(message); }

void SandboxPluginRuntime::resetTransport() {
    inputWriter_.reset();
    resultReader_.reset();
    inputMemory_.reset();
    resultMemory_.reset();
    applier_.reset();
    assetBridge_.reset();
    snapshotSlotBytes_ = 0;
}

} // namespace hbn::plugin::sandbox
