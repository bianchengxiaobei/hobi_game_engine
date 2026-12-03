#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/plugin/sandbox_command_queue.hpp>
#include <hbn/plugin/sandbox_command_wire.hpp>
#include <hbn/plugin/sandbox_host_controller.hpp>
#include <hbn/plugin/sandbox_path.hpp>

namespace hbn::plugin::sandbox {

inline constexpr std::size_t kSandboxAssetMaxLocationBytes = 4096;
inline constexpr std::size_t kSandboxAssetMaxTypeNameBytes = 128;
inline constexpr std::size_t kSandboxAssetMaxExtensionBytes = 32;
inline constexpr std::size_t kSandboxAssetTypeHeaderBytes = 4;

inline bool isSandboxAssetCommandKind(SandboxCommandKind kind) noexcept {
    switch (kind) {
    case SandboxCommandKind::LoadAsset:
    case SandboxCommandKind::ReleaseAsset:
    case SandboxCommandKind::RegisterAssetType:
        return true;
    default:
        return false;
    }
}

struct SandboxAssetRecord {
    std::uint64_t handle = 0;
    std::string resolvedPath;
};

struct SandboxAssetBackend {
    std::function<Result<SandboxAssetRecord>(std::string_view location)> load;
    std::function<void(std::uint64_t handle)> release;
    std::function<bool(std::string_view name, std::string_view extension)> validateType;
};

struct SandboxAssetBridgeConfig {
    SandboxAssetBackend backend;
    std::vector<std::string> allowedRoots;
    std::size_t maxAssets = 1024;
    std::size_t maxAssetTypes = 256;
};

inline Result<std::vector<std::byte>> encodeSandboxAssetTypeRequest(std::string_view name,
                                                                    std::string_view extension) {
    if (name.empty() || name.size() > kSandboxAssetMaxTypeNameBytes ||
        extension.size() > kSandboxAssetMaxExtensionBytes) {
        return Result<std::vector<std::byte>>::failure("sandbox asset type request is invalid");
    }
    std::vector<std::byte> payload(kSandboxAssetTypeHeaderBytes + name.size() + extension.size());
    detail::writeU16(payload.data(), static_cast<std::uint16_t>(name.size()));
    detail::writeU16(payload.data() + 2, static_cast<std::uint16_t>(extension.size()));
    std::copy_n(reinterpret_cast<const std::byte*>(name.data()), name.size(),
                payload.begin() + static_cast<std::ptrdiff_t>(kSandboxAssetTypeHeaderBytes));
    std::copy_n(reinterpret_cast<const std::byte*>(extension.data()), extension.size(),
                payload.begin() +
                    static_cast<std::ptrdiff_t>(kSandboxAssetTypeHeaderBytes + name.size()));
    return Result<std::vector<std::byte>>::success(std::move(payload));
}

inline Result<std::pair<std::string, std::string>>
decodeSandboxAssetTypeRequest(std::span<const std::byte> payload) {
    if (payload.size() < kSandboxAssetTypeHeaderBytes) {
        return Result<std::pair<std::string, std::string>>::failure(
            "sandbox asset type request is truncated");
    }
    const std::size_t nameBytes = detail::readU16(payload.data());
    const std::size_t extensionBytes = detail::readU16(payload.data() + 2);
    if (nameBytes == 0 || nameBytes > kSandboxAssetMaxTypeNameBytes ||
        extensionBytes > kSandboxAssetMaxExtensionBytes ||
        payload.size() != kSandboxAssetTypeHeaderBytes + nameBytes + extensionBytes) {
        return Result<std::pair<std::string, std::string>>::failure(
            "sandbox asset type request has invalid sizes");
    }
    std::string name(reinterpret_cast<const char*>(payload.data() + kSandboxAssetTypeHeaderBytes),
                     nameBytes);
    std::string extension(
        reinterpret_cast<const char*>(payload.data() + kSandboxAssetTypeHeaderBytes + nameBytes),
        extensionBytes);
    return Result<std::pair<std::string, std::string>>::success(
        std::make_pair(std::move(name), std::move(extension)));
}

class SandboxAssetBridge {
  public:
    explicit SandboxAssetBridge(SandboxAssetBridgeConfig config) : config_(std::move(config)) {}

    SandboxAssetBridge(const SandboxAssetBridge&) = delete;
    SandboxAssetBridge& operator=(const SandboxAssetBridge&) = delete;
    SandboxAssetBridge(SandboxAssetBridge&&) = delete;
    SandboxAssetBridge& operator=(SandboxAssetBridge&&) = delete;

    Result<void> initialize() {
        canonicalRoots_.clear();
        canonicalRoots_.reserve(config_.allowedRoots.size());
        for (const std::string& root : config_.allowedRoots) {
            const Result<std::string> canonical = canonicalizeRoot(root);
            if (!canonical.hasValue()) {
                return Result<void>::failure(canonical.error());
            }
            canonicalRoots_.push_back(canonical.value());
        }
        initialized_ = true;
        return Result<void>::success();
    }

    Result<SandboxCommandOutcome> handle(const SandboxReceivedCommand& received) {
        if (!initialized_) {
            return Result<SandboxCommandOutcome>::failure(
                "sandbox asset bridge is not initialized");
        }
        switch (received.command.kind) {
        case SandboxCommandKind::LoadAsset:
            return load(received);
        case SandboxCommandKind::ReleaseAsset:
            return release(received);
        case SandboxCommandKind::RegisterAssetType:
            return registerType(received);
        default:
            return Result<SandboxCommandOutcome>::failure(
                "sandbox asset bridge received a non-asset command");
        }
    }

    void releaseAll() noexcept {
        if (config_.backend.release) {
            for (const auto& [handle, record] : assets_) {
                try {
                    config_.backend.release(handle);
                } catch (...) {
                }
                (void)record;
            }
        }
        assets_.clear();
        typeNames_.clear();
        nextTypeId_ = 1;
    }

    bool ownsAsset(std::uint64_t handle) const noexcept { return assets_.contains(handle); }
    std::size_t assetCount() const noexcept { return assets_.size(); }
    std::size_t assetTypeCount() const noexcept { return typeNames_.size(); }

  private:
    static Result<std::string> canonicalizeRoot(std::string_view root) {
        return canonicalizeSandboxDirectory(root);
    }

    Result<SandboxCommandOutcome> load(const SandboxReceivedCommand& received) {
        if (!config_.backend.load) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        if (assets_.size() >= config_.maxAssets) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        if (received.command.payload.empty() ||
            received.command.payload.size() > kSandboxAssetMaxLocationBytes) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        const std::string_view raw(reinterpret_cast<const char*>(received.command.payload.data()),
                                   received.command.payload.size());
        if (raw.find('\0') != std::string_view::npos) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }

        Result<SandboxAssetRecord> record = config_.backend.load(raw);
        if (!record.hasValue()) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        if (record.value().handle == 0 || !ownsPath(record.value().resolvedPath)) {
            if (record.value().handle != 0 && config_.backend.release) {
                config_.backend.release(record.value().handle);
            }
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        if (!assets_.emplace(record.value().handle, record.value()).second) {
            if (config_.backend.release) {
                config_.backend.release(record.value().handle);
            }
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        return Result<SandboxCommandOutcome>::success(
            SandboxCommandOutcome{SandboxCommandStatus::Ok, record.value().handle});
    }

    Result<SandboxCommandOutcome> release(const SandboxReceivedCommand& received) {
        const auto it = assets_.find(received.command.entity);
        if (it == assets_.end()) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        if (config_.backend.release) {
            config_.backend.release(it->first);
        }
        assets_.erase(it);
        return Result<SandboxCommandOutcome>::success(
            SandboxCommandOutcome{SandboxCommandStatus::Ok, 0});
    }

    Result<SandboxCommandOutcome> registerType(const SandboxReceivedCommand& received) {
        if (typeNames_.size() >= config_.maxAssetTypes) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        const Result<std::pair<std::string, std::string>> decoded =
            decodeSandboxAssetTypeRequest(received.command.payload);
        if (!decoded.hasValue()) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        const auto& [name, extension] = decoded.value();
        if (typeNames_.contains(name) ||
            (config_.backend.validateType && !config_.backend.validateType(name, extension))) {
            return Result<SandboxCommandOutcome>::success(
                SandboxCommandOutcome{SandboxCommandStatus::Rejected, 0});
        }
        typeNames_.insert(name);
        return Result<SandboxCommandOutcome>::success(
            SandboxCommandOutcome{SandboxCommandStatus::Ok, nextTypeId_++});
    }

    bool ownsPath(std::string_view path) const {
        if (path.empty() || canonicalRoots_.empty()) {
            return false;
        }
        return isSandboxPathWithinRoots(path, canonicalRoots_);
    }

    SandboxAssetBridgeConfig config_;
    std::vector<std::string> canonicalRoots_;
    std::unordered_map<std::uint64_t, SandboxAssetRecord> assets_;
    std::unordered_set<std::string> typeNames_;
    std::uint64_t nextTypeId_ = 1;
    bool initialized_ = false;
};

} // namespace hbn::plugin::sandbox
