#include <hbn/asset/asset.hpp>
#include <hbn/core/frame_profiler.hpp>
#include <hbn/core/profile.hpp>

#include <hbn/core/log.hpp>

#include <tracy/Tracy.hpp>

#include <algorithm>
#include <chrono>
#include <set>
#include <unordered_map>
#include <utility>

#if defined(HBN_HAS_PARCEL)
#include <parcel/assets/animation_clip_asset.hpp>
#include <parcel/assets/raw_file_asset.hpp>
#include <parcel/runtime/asset_system.hpp>
#include <parcel/runtime/asset_types.hpp>
#include <parcel/runtime/handle.hpp>
#include <parcel/runtime/resource_package.hpp>
#include <parcel/serialize/manifest.hpp>
#endif

namespace hbn::asset {

struct RawAssetReader::Impl {
#if defined(HBN_HAS_PARCEL)
    std::shared_ptr<parcel::runtime::RawFileReader> reader;
    std::shared_ptr<void> lease;
#endif
};

namespace {

constexpr char kHexDigits[] = "0123456789abcdef";

} // namespace

bool AssetGuid::valid() const noexcept {
    return std::any_of(bytes.begin(), bytes.end(), [](std::uint8_t value) { return value != 0; });
}

std::string AssetGuid::toHex() const {
    std::string result;
    result.reserve(bytes.size() * 2);
    for (std::uint8_t value : bytes) {
        result.push_back(kHexDigits[value >> 4]);
        result.push_back(kHexDigits[value & 0x0f]);
    }
    return result;
}

#if defined(HBN_HAS_PARCEL)

namespace {

AssetGuid toEngineGuid(const parcel::core::AssetGuid& guid) {
    AssetGuid result;
    std::copy(guid.bytes.begin(), guid.bytes.end(), result.bytes.begin());
    return result;
}

parcel::core::AssetGuid toParcelGuid(AssetGuid guid) {
    parcel::core::AssetGuid result;
    result.bytes = guid.bytes;
    return result;
}

AssetInfo toEngineInfo(const parcel::runtime::AssetInfo& info) {
    AssetInfo result;
    result.guid = toEngineGuid(info.asset_guid);
    result.address = info.address;
    result.path = info.asset_path;
    result.type = info.type_name;
    result.tags = info.tags;
    return result;
}

AssetState toEngineState(parcel::core::OperationStatus status) {
    switch (status) {
    case parcel::core::OperationStatus::None:
    case parcel::core::OperationStatus::Running:
        return AssetState::Loading;
    case parcel::core::OperationStatus::Succeeded:
        return AssetState::Ready;
    case parcel::core::OperationStatus::Failed:
    case parcel::core::OperationStatus::Canceled:
        return AssetState::Failed;
    }
    return AssetState::Failed;
}

} // namespace

struct AssetService::Impl {
    struct Entry {
        parcel::runtime::AssetHandle handle;
        AssetKind kind = AssetKind::Raw;
        std::uint32_t generation = 1;
        bool active = false;
        std::string packageName;
    };

    struct PackageRecord {
        LanguagePackMount mount;
        parcel::runtime::ResourcePackage* package = nullptr;
        std::vector<std::weak_ptr<void>> readers;
    };

    struct RawOpenResult {
        std::shared_ptr<parcel::runtime::RawFileReader> reader;
        std::shared_ptr<void> lease;
    };

    bool initialize(const AssetConfig& config, std::string* error) {
        shutdown();
        updateStats = {};
        config_ = {};
        if (config.packageName.empty()) {
            if (error != nullptr) {
                *error = "asset package name is required";
            }
            return false;
        }
        if (config.playMode == AssetPlayMode::Package && config.root.empty()) {
            if (error != nullptr) {
                *error = "asset package root is required";
            }
            return false;
        }
        if (config.playMode == AssetPlayMode::EditorSimulate && config.simulateRoot.empty()) {
            if (error != nullptr) {
                *error = "editor simulate root is required";
            }
            return false;
        }

        auto system = std::make_unique<parcel::runtime::AssetSystem>();
        parcel::runtime::AssetSystemOptions systemOptions;
        systemOptions.worker_threads = config.workerThreads;
        if (config.frameBudgetMs > 0.0) {
            systemOptions.frame_budget = std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::duration<double, std::milli>(config.frameBudgetMs));
        }
        auto systemResult = system->Initialize(systemOptions);
        if (!systemResult) {
            if (error != nullptr) {
                *error = systemResult.GetError().ToString();
            }
            return false;
        }

        config_ = config;
        system_ = std::move(system);
        package_ = createPackage(config_.packageName, config_.root,
                                 config_.playMode == AssetPlayMode::EditorSimulate, error);
        if (package_ == nullptr) {
            system_->Shutdown();
            system_.reset();
            config_ = {};
            return false;
        }

        entries_.clear();
        languagePackages_.clear();
        activeLocale_.clear();
        initialized_ = true;
        return true;
    }

    parcel::runtime::ResourcePackage* createPackage(std::string_view name, std::string_view root,
                                                    bool editorSimulate, std::string* error) {
        if (system_ == nullptr) {
            if (error != nullptr) {
                *error = "asset system is not initialized";
            }
            return nullptr;
        }
        parcel::runtime::ResourcePackageOptions packageOptions;
        packageOptions.package_name = std::string(name);
        if (editorSimulate) {
            packageOptions.play_mode = parcel::runtime::PlayMode::EditorSimulate;
            packageOptions.simulate_root = config_.simulateRoot;
            packageOptions.simulate_manifest = config_.simulateManifest;
        } else {
            packageOptions.builtin_root = std::string(root);
        }
        packageOptions.verify_bundle_on_load = config_.verifyBundleOnLoad;
        packageOptions.auto_unload_bundle_when_unused = false;
        auto packageResult = system_->CreatePackage(packageOptions);
        if (!packageResult) {
            if (error != nullptr) {
                *error = packageResult.GetError().ToString();
            }
            return nullptr;
        }
        return packageResult.Value();
    }

    bool reloadManifest(std::string* error) {
        if (error != nullptr) {
            error->clear();
        }
        if (!initialized_ || package_ == nullptr) {
            if (error != nullptr) {
                *error = "asset service is not initialized";
            }
            return false;
        }
        if (config_.playMode == AssetPlayMode::EditorSimulate) {
            auto rescanned = package_->RescanSimulateAssets();
            if (!rescanned) {
                if (error != nullptr) {
                    *error = rescanned.GetError().ToString();
                }
                return false;
            }
        }
        auto reloaded = package_->ReloadManifest();
        if (!reloaded) {
            if (error != nullptr) {
                *error = reloaded.GetError().ToString();
            }
            return false;
        }
        return true;
    }

    AssetPlayMode playMode() const noexcept { return config_.playMode; }

    void shutdown() noexcept {
        for (Entry& entry : entries_) {
            if (entry.active) {
                entry.handle.Release();
                entry.handle = {};
                entry.active = false;
            }
        }
        updateStats = {};
        entries_.clear();
        if (system_ != nullptr) {
            for (PackageRecord& record : languagePackages_) {
                (void)system_->DestroyPackage(record.mount.name);
            }
            if (!config_.packageName.empty()) {
                (void)system_->DestroyPackage(config_.packageName);
            }
            system_->Shutdown();
            system_.reset();
        }
        languagePackages_.clear();
        activeLocale_.clear();
        package_ = nullptr;
        config_ = {};
        initialized_ = false;
    }

    void update(double budgetMs) {
        ZoneNamedN(hbnAssetUpdateZone, "AssetService::update", hbn::profile::tracyEnabled());
        HBN_PROFILE_SCOPE("AssetService::update", hbn::profile::ProfileCategory::Asset);
        if (!initialized_ || system_ == nullptr) {
            return;
        }
        const auto started = std::chrono::steady_clock::now();
        if (budgetMs < 0.0) {
            system_->Update();
        } else {
            system_->Update(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::duration<double, std::milli>(budgetMs)));
        }
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started)
                .count();
        if (hbn::profile::tracyEnabled()) {
            TracyPlot("AssetService.UpdateMs", elapsedMs);
        }
        updateStats.lastUpdateMs = elapsedMs;
        updateStats.maxUpdateMs = std::max(updateStats.maxUpdateMs, elapsedMs);
        ++updateStats.updateCount;
    }

    parcel::runtime::ResourcePackage* activePackage() const noexcept {
        if (activeLocale_.empty()) {
            return nullptr;
        }
        for (const PackageRecord& record : languagePackages_) {
            if (record.mount.locale == activeLocale_) {
                return record.package;
            }
        }
        return nullptr;
    }

    PackageRecord* languageRecord(std::string_view locale) noexcept {
        for (PackageRecord& record : languagePackages_) {
            if (record.mount.locale == locale) {
                return &record;
            }
        }
        return nullptr;
    }

    PackageRecord* packageRecord(parcel::runtime::ResourcePackage* package) noexcept {
        for (PackageRecord& record : languagePackages_) {
            if (record.package == package) {
                return &record;
            }
        }
        return nullptr;
    }

    parcel::runtime::ResourcePackage* selectPackage(std::string_view location) const noexcept {
        if (parcel::runtime::ResourcePackage* active = activePackage();
            active != nullptr && active->GetAssetInfo(location)) {
            return active;
        }
        return package_;
    }

    bool languagePackInUse(const PackageRecord& record) const noexcept {
        for (const Entry& entry : entries_) {
            if (entry.active && entry.packageName == record.mount.name) {
                return true;
            }
        }
        for (const std::weak_ptr<void>& reader : record.readers) {
            if (!reader.expired()) {
                return true;
            }
        }
        return false;
    }

    AssetHandle load(std::string_view location, AssetKind kind, int priority) {
        ZoneNamedN(hbnAssetLoadZone, "AssetService::load", hbn::profile::tracyEnabled());
        HBN_PROFILE_SCOPE("AssetService::load", hbn::profile::ProfileCategory::Asset);
        if (!initialized_ || package_ == nullptr || location.empty()) {
            return {};
        }
        parcel::runtime::ResourcePackage* package = selectPackage(location);
        if (package == nullptr) {
            return {};
        }
        const auto info = package->GetAssetInfo(location);
        if (!info) {
            HBN_LOG_WARN("asset") << "missing asset: " << location;
            return {};
        }

        parcel::assets::TypeId type = parcel::assets::kInvalidTypeId;
        switch (kind) {
        case AssetKind::Mesh:
            type = parcel::assets::kMeshAssetType;
            break;
        case AssetKind::Texture:
            type = parcel::assets::kTextureAssetType;
            break;
        case AssetKind::Material:
            type = parcel::assets::kMaterialAssetType;
            break;
        case AssetKind::Scene:
            type = parcel::assets::kSceneAssetType;
            break;
        case AssetKind::PipelineSettings:
            type = parcel::assets::kPipelineSettingsAssetType;
            break;
        case AssetKind::FrameSettings:
            type = parcel::assets::kFrameSettingsAssetType;
            break;
        case AssetKind::PostProcessProfile:
            type = parcel::assets::kPostProcessProfileAssetType;
            break;
        case AssetKind::ShadowSettings:
            type = parcel::assets::kShadowSettingsAssetType;
            break;
        case AssetKind::VolumetricFogProfile:
            type = parcel::assets::kVolumetricFogProfileAssetType;
            break;
        case AssetKind::IesProfile:
            type = parcel::assets::kIesProfileAssetType;
            break;
        case AssetKind::Sprite:
            type = parcel::assets::kSpriteAssetType;
            break;
        case AssetKind::AnimationClip:
            type = parcel::assets::kAnimationClipAssetType;
            break;
        case AssetKind::Raw:
            break;
        }
        auto native = package->LoadAssetAsync(location, type, priority);
        if (!native.IsValid()) {
            return {};
        }

        std::size_t slotIndex = entries_.size();
        for (std::size_t index = 0; index < entries_.size(); ++index) {
            if (!entries_[index].active) {
                slotIndex = index;
                break;
            }
        }
        if (slotIndex == entries_.size()) {
            Entry newEntry;
            newEntry.generation = 1;
            entries_.push_back(std::move(newEntry));
        }

        Entry& entry = entries_[slotIndex];
        entry.handle = std::move(native);
        entry.kind = kind;
        if (entry.generation == 0) {
            entry.generation = 1;
        } else {
            ++entry.generation;
        }
        entry.active = true;
        entry.packageName = std::string(package->Name());

        AssetHandle result;
        result.guid = toEngineGuid(info->asset_guid);
        result.generation = entry.generation;
        result.packageSlot = static_cast<std::uint32_t>(slotIndex + 1);
        return result;
    }

    RawOpenResult openRaw(std::string_view location, std::string* error) {
        if (!initialized_ || package_ == nullptr) {
            if (error != nullptr) {
                *error = "asset service is not initialized";
            }
            return {};
        }
        parcel::runtime::ResourcePackage* package = selectPackage(location);
        if (package == nullptr) {
            if (error != nullptr) {
                *error = "asset package is not initialized";
            }
            return {};
        }
        auto result = package->OpenRawFile(location);
        if (!result) {
            if (error != nullptr) {
                *error = result.GetError().ToString();
            }
            return {};
        }
        RawOpenResult openResult;
        openResult.reader = std::move(result).Value();
        if (PackageRecord* record = packageRecord(package); record != nullptr) {
            openResult.lease = std::make_shared<int>(0);
            record->readers.push_back(openResult.lease);
        }
        return openResult;
    }

    AssetState state(AssetHandle handle) const noexcept {
        const Entry* entry = findEntry(handle);
        if (entry == nullptr) {
            return AssetState::Invalid;
        }
        return toEngineState(entry->handle.Status());
    }

    std::span<const std::byte> bytes(AssetHandle handle) const noexcept {
        const Entry* entry = findEntry(handle);
        if (entry == nullptr ||
            entry->handle.Status() != parcel::core::OperationStatus::Succeeded) {
            return {};
        }
        if (const auto* raw = entry->handle.Get<parcel::assets::RawFileAsset>()) {
            return raw->data;
        }
        return entry->handle.Data();
    }

    bool readAnimationClip(AssetHandle handle, AnimationClipData& out, std::string* error) const {
        out = {};
        const Entry* entry = findEntry(handle);
        if (entry == nullptr ||
            entry->handle.Status() != parcel::core::OperationStatus::Succeeded) {
            if (error != nullptr) {
                *error = "animation clip asset is not ready";
            }
            return false;
        }
        const auto* clip = entry->handle.Get<parcel::assets::AnimationClipAsset>();
        if (clip == nullptr) {
            if (error != nullptr) {
                *error = "asset is not an AnimationClipAsset";
            }
            return false;
        }
        out.name = clip->name;
        out.duration = clip->duration;
        out.channels.reserve(clip->channels.size());
        for (const parcel::assets::AnimationChannel& source : clip->channels) {
            if (source.values.size() != source.times.size()) {
                if (error != nullptr) {
                    *error = "animation channel key/value counts do not match";
                }
                out = {};
                return false;
            }
            AnimationChannelData channel;
            channel.target = source.target.value;
            switch (source.path) {
            case parcel::assets::AnimationPath::Translation:
                channel.path = AnimationChannelPath::Translation;
                break;
            case parcel::assets::AnimationPath::Rotation:
                channel.path = AnimationChannelPath::Rotation;
                break;
            case parcel::assets::AnimationPath::Scale:
                channel.path = AnimationChannelPath::Scale;
                break;
            case parcel::assets::AnimationPath::Weights:
                channel.path = AnimationChannelPath::Weights;
                break;
            }
            channel.step = source.interpolation == parcel::assets::AnimationInterpolation::Step;
            channel.cubic =
                source.interpolation == parcel::assets::AnimationInterpolation::CubicSpline;
            channel.times = source.times;
            channel.values.reserve(source.values.size());
            for (const parcel::Vec4& value : source.values) {
                channel.values.push_back({value.x, value.y, value.z, value.w});
            }
            const auto copyTangents = [](const std::vector<parcel::Vec4>& sourceTangents,
                                         std::vector<std::array<float, 4>>& targetTangents) {
                targetTangents.reserve(sourceTangents.size());
                for (const parcel::Vec4& tangent : sourceTangents) {
                    targetTangents.push_back({tangent.x, tangent.y, tangent.z, tangent.w});
                }
            };
            copyTangents(source.in_tangents, channel.inTangents);
            copyTangents(source.out_tangents, channel.outTangents);
            out.channels.push_back(std::move(channel));
        }
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    void release(AssetHandle handle) noexcept {
        Entry* entry = findEntry(handle);
        if (entry == nullptr) {
            return;
        }
        entry->handle.Release();
        entry->handle = {};
        entry->active = false;
        ++entry->generation;
    }

    std::vector<AssetInfo> assets() const {
        std::vector<AssetInfo> result;
        if (package_ == nullptr) {
            return result;
        }
        const auto baseInfos = package_->GetAllAssetInfos();
        result.reserve(baseInfos.size());
        std::unordered_map<std::string, std::size_t> byAddress;
        for (const auto& info : baseInfos) {
            byAddress.emplace(info.address, result.size());
            result.push_back(toEngineInfo(info));
        }
        if (parcel::runtime::ResourcePackage* active = activePackage(); active != nullptr) {
            const auto activeInfos = active->GetAllAssetInfos();
            result.reserve(result.size() + activeInfos.size());
            for (const auto& info : activeInfos) {
                const AssetInfo engineInfo = toEngineInfo(info);
                const std::string key =
                    engineInfo.address.empty() ? engineInfo.guid.toHex() : engineInfo.address;
                const auto found = byAddress.find(key);
                if (found == byAddress.end()) {
                    byAddress.emplace(key, result.size());
                    result.push_back(engineInfo);
                } else {
                    result[found->second] = engineInfo;
                }
            }
        }
        return result;
    }

    std::vector<AssetDependency> dependencies(std::string_view location) const {
        if (package_ == nullptr) {
            return {};
        }
        parcel::runtime::ResourcePackage* package = selectPackage(location);
        if (package == nullptr) {
            return {};
        }
        const auto manifest = package->Manifest();
        if (manifest == nullptr) {
            return {};
        }
        const auto* source = manifest->FindAssetByAddress(location);
        if (source == nullptr) {
            source = manifest->FindAssetByPath(location);
        }
        if (source == nullptr || source->dependent_bundle_ids.empty()) {
            return {};
        }
        std::set<std::uint32_t> bundleIds(source->dependent_bundle_ids.begin(),
                                          source->dependent_bundle_ids.end());
        std::vector<AssetDependency> result;
        std::set<std::pair<std::string, std::string>> seen;
        for (const auto& asset : manifest->Assets()) {
            if (asset.asset_guid == source->asset_guid || !bundleIds.contains(asset.bundle_index)) {
                continue;
            }
            const std::string address(asset.address);
            const std::string type(asset.type_name);
            if (!seen.emplace(address, type).second) {
                continue;
            }
            result.push_back(AssetDependency{toEngineGuid(asset.asset_guid), address, type});
        }
        std::sort(result.begin(), result.end(),
                  [](const AssetDependency& left, const AssetDependency& right) {
                      return left.address < right.address;
                  });
        return result;
    }

    std::optional<AssetInfo> find(std::string_view location) const {
        if (package_ == nullptr) {
            return std::nullopt;
        }
        parcel::runtime::ResourcePackage* package = selectPackage(location);
        if (package == nullptr) {
            return std::nullopt;
        }
        const auto info = package->GetAssetInfo(location);
        if (!info) {
            return std::nullopt;
        }
        return toEngineInfo(*info);
    }

    std::optional<AssetInfo> findByGuid(AssetGuid guid) const {
        if (package_ == nullptr || !guid.valid()) {
            return std::nullopt;
        }
        const parcel::core::AssetGuid parcelGuid = toParcelGuid(guid);
        parcel::runtime::ResourcePackage* active = activePackage();
        if (active != nullptr) {
            if (const auto info = active->GetAssetInfoByGuid(parcelGuid)) {
                return toEngineInfo(*info);
            }
        }
        if (const auto info = package_->GetAssetInfoByGuid(parcelGuid)) {
            if (active != nullptr) {
                if (const auto localized = active->GetAssetInfo(info->address)) {
                    return toEngineInfo(*localized);
                }
            }
            return toEngineInfo(*info);
        }
        return std::nullopt;
    }

    bool mountLanguagePack(const LanguagePackMount& mount, std::string* error) {
        if (error != nullptr) {
            error->clear();
        }
        if (!initialized_ || system_ == nullptr) {
            if (error != nullptr) {
                *error = "asset service is not initialized";
            }
            return false;
        }
        if (mount.name.empty() || mount.root.empty() || mount.locale.empty()) {
            if (error != nullptr) {
                *error = "language pack name, root and locale are required";
            }
            return false;
        }
        if (mount.name == config_.packageName || languageRecord(mount.locale) != nullptr) {
            if (error != nullptr) {
                *error = "language pack name or locale is already mounted";
            }
            return false;
        }
        for (const PackageRecord& record : languagePackages_) {
            if (record.mount.name == mount.name) {
                if (error != nullptr) {
                    *error = "language pack name or locale is already mounted";
                }
                return false;
            }
        }
        parcel::runtime::ResourcePackage* package =
            createPackage(mount.name, mount.root, false, error);
        if (package == nullptr) {
            return false;
        }
        languagePackages_.push_back(PackageRecord{mount, package, {}});
        return true;
    }

    bool unmountLanguagePack(std::string_view locale, std::string* error) {
        if (error != nullptr) {
            error->clear();
        }
        PackageRecord* record = languageRecord(locale);
        if (record == nullptr) {
            if (error != nullptr) {
                *error = "language pack is not mounted";
            }
            return false;
        }
        if (languagePackInUse(*record)) {
            if (error != nullptr) {
                *error = "language pack is still in use";
            }
            return false;
        }
        const std::string name = record->mount.name;
        parcel::core::Result<void> destroyed;
        if (system_ != nullptr) {
            destroyed = system_->DestroyPackage(name);
        }
        if (!destroyed) {
            if (error != nullptr) {
                *error = destroyed.GetError().ToString();
            }
            return false;
        }
        if (activeLocale_ == locale) {
            activeLocale_.clear();
        }
        for (std::size_t index = 0; index < languagePackages_.size(); ++index) {
            if (languagePackages_[index].mount.name == name) {
                languagePackages_.erase(languagePackages_.begin() +
                                        static_cast<std::ptrdiff_t>(index));
                break;
            }
        }
        return true;
    }

    bool setActiveLanguagePack(std::string_view locale) {
        if (locale.empty()) {
            if (PackageRecord* previous = languageRecord(activeLocale_);
                previous != nullptr && previous->package != nullptr) {
                previous->package->SetPriority(0);
            }
            activeLocale_.clear();
            return true;
        }
        PackageRecord* record = languageRecord(locale);
        if (record == nullptr || record->package == nullptr) {
            return false;
        }
        if (PackageRecord* previous = languageRecord(activeLocale_);
            previous != nullptr && previous->package != nullptr) {
            previous->package->SetPriority(0);
        }
        activeLocale_ = std::string(locale);
        record->package->SetPriority(1);
        return true;
    }

    std::string_view activeLanguagePack() const noexcept { return activeLocale_; }

    std::vector<LanguagePackMount> mountedLanguagePacks() const {
        std::vector<LanguagePackMount> result;
        result.reserve(languagePackages_.size());
        for (const PackageRecord& record : languagePackages_) {
            result.push_back(record.mount);
        }
        return result;
    }

    const void* readyAsset(AssetHandle handle) const noexcept {
        const Entry* entry = findEntry(handle);
        if (entry == nullptr ||
            entry->handle.Status() != parcel::core::OperationStatus::Succeeded) {
            return nullptr;
        }
        return entry->handle.GetObject();
    }

    AssetKind assetKind(AssetHandle handle) const noexcept {
        const Entry* entry = findEntry(handle);
        return entry != nullptr ? entry->kind : AssetKind::Raw;
    }

    std::size_t handleCount() const noexcept {
        return static_cast<std::size_t>(std::count_if(
            entries_.begin(), entries_.end(), [](const Entry& entry) { return entry.active; }));
    }

    bool leaks() const {
        if (system_ == nullptr) {
            return true;
        }
        return system_->Leaks().Empty();
    }

    std::string leakReport() const {
        if (system_ == nullptr) {
            return {};
        }
        return system_->LeakReportText();
    }

    Entry* findEntry(const AssetHandle& handle) noexcept {
        if (handle.packageSlot == 0 || handle.packageSlot > entries_.size()) {
            return nullptr;
        }
        Entry& entry = entries_[handle.packageSlot - 1];
        if (!entry.active || entry.generation != handle.generation) {
            return nullptr;
        }
        return &entry;
    }

    const Entry* findEntry(const AssetHandle& handle) const noexcept {
        if (handle.packageSlot == 0 || handle.packageSlot > entries_.size()) {
            return nullptr;
        }
        const Entry& entry = entries_[handle.packageSlot - 1];
        if (!entry.active || entry.generation != handle.generation) {
            return nullptr;
        }
        return &entry;
    }

    AssetConfig config_;
    AssetUpdateStats updateStats;
    std::unique_ptr<parcel::runtime::AssetSystem> system_;
    parcel::runtime::ResourcePackage* package_ = nullptr;
    std::vector<Entry> entries_;
    std::vector<PackageRecord> languagePackages_;
    std::string activeLocale_;
    bool initialized_ = false;
};

#else

struct AssetService::Impl {
    bool initialize(const AssetConfig&, std::string* error) {
        if (error != nullptr) {
            *error = "Parcel asset runtime is unavailable";
        }
        return false;
    }
    bool reloadManifest(std::string* error) {
        if (error != nullptr) {
            *error = "Parcel asset runtime is unavailable";
        }
        return false;
    }
    AssetPlayMode playMode() const noexcept { return AssetPlayMode::Package; }
    void shutdown() noexcept { updateStats = {}; }
    void update(double) {}
    AssetHandle load(std::string_view, AssetKind, int) { return {}; }
    AssetState state(AssetHandle) const noexcept { return AssetState::Invalid; }
    std::span<const std::byte> bytes(AssetHandle) const noexcept { return {}; }
    bool readAnimationClip(AssetHandle, AnimationClipData&, std::string* error) const {
        if (error != nullptr) {
            *error = "Parcel asset runtime is unavailable";
        }
        return false;
    }
    void release(AssetHandle) noexcept {}
    std::vector<AssetInfo> assets() const { return {}; }
    std::vector<AssetDependency> dependencies(std::string_view) const { return {}; }
    std::optional<AssetInfo> find(std::string_view) const { return std::nullopt; }
    std::optional<AssetInfo> findByGuid(AssetGuid) const { return std::nullopt; }
    bool mountLanguagePack(const LanguagePackMount&, std::string* error) {
        if (error != nullptr) {
            *error = "Parcel asset runtime is unavailable";
        }
        return false;
    }
    bool unmountLanguagePack(std::string_view, std::string* error) {
        if (error != nullptr) {
            *error = "Parcel asset runtime is unavailable";
        }
        return false;
    }
    bool setActiveLanguagePack(std::string_view) { return false; }
    std::string_view activeLanguagePack() const noexcept { return {}; }
    std::vector<LanguagePackMount> mountedLanguagePacks() const { return {}; }
    const void* readyAsset(AssetHandle) const noexcept { return nullptr; }
    AssetKind assetKind(AssetHandle) const noexcept { return AssetKind::Raw; }
    std::size_t handleCount() const noexcept { return 0; }
    bool leaks() const { return true; }
    std::string leakReport() const { return {}; }
    AssetUpdateStats updateStats;
    bool initialized_ = false;
};

#endif

AssetService::AssetService() : impl_(std::make_unique<Impl>()) {}

AssetService::~AssetService() { shutdown(); }

bool AssetService::initialize(const AssetConfig& config, std::string* error) {
    return impl_->initialize(config, error);
}

void AssetService::shutdown() { impl_->shutdown(); }

bool AssetService::initialized() const noexcept { return impl_->initialized_; }

AssetPlayMode AssetService::playMode() const noexcept { return impl_->playMode(); }

bool AssetService::reloadManifest(std::string* error) { return impl_->reloadManifest(error); }

void AssetService::update(double budgetMs) { impl_->update(budgetMs); }

const AssetUpdateStats& AssetService::updateStats() const noexcept { return impl_->updateStats; }

AssetHandle AssetService::load(std::string_view location, int priority) {
    return impl_->load(location, AssetKind::Raw, priority);
}

AssetHandle AssetService::load(std::string_view location, AssetKind kind, int priority) {
    return impl_->load(location, kind, priority);
}

AssetHandle AssetService::loadAsync(std::string_view location, int priority) {
    return load(location, priority);
}

AssetHandle AssetService::loadAsync(std::string_view location, AssetKind kind, int priority) {
    return load(location, kind, priority);
}

RawAssetReader::RawAssetReader(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

RawAssetReader::~RawAssetReader() = default;

bool RawAssetReader::valid() const noexcept {
#if defined(HBN_HAS_PARCEL)
    return impl_ != nullptr && impl_->reader != nullptr;
#else
    return false;
#endif
}

std::uint64_t RawAssetReader::size() const noexcept {
#if defined(HBN_HAS_PARCEL)
    return impl_ != nullptr && impl_->reader != nullptr ? impl_->reader->Size() : 0;
#else
    return 0;
#endif
}

bool RawAssetReader::read(std::uint64_t offset, std::span<std::byte> out,
                          std::string* error) const {
#if defined(HBN_HAS_PARCEL)
    if (impl_ == nullptr || impl_->reader == nullptr) {
        if (error != nullptr) {
            *error = "raw asset reader is not initialized";
        }
        return false;
    }
    auto bytes = impl_->reader->Read(offset, static_cast<std::uint64_t>(out.size()));
    if (!bytes) {
        if (error != nullptr) {
            *error = bytes.GetError().ToString();
        }
        return false;
    }
    if (bytes.Value().size() != out.size()) {
        if (error != nullptr) {
            *error = "raw asset reader returned an unexpected range size";
        }
        return false;
    }
    std::copy(bytes.Value().begin(), bytes.Value().end(), out.begin());
    return true;
#else
    (void)offset;
    (void)out;
    if (error != nullptr) {
        *error = "Parcel asset runtime is unavailable";
    }
    return false;
#endif
}

std::unique_ptr<RawAssetReader> AssetService::openRaw(std::string_view location,
                                                      std::string* error) {
#if defined(HBN_HAS_PARCEL)
    auto native = impl_->openRaw(location, error);
    if (!native.reader) {
        return nullptr;
    }
    auto state = std::make_unique<RawAssetReader::Impl>();
    state->reader = std::move(native.reader);
    state->lease = std::move(native.lease);
    return std::unique_ptr<RawAssetReader>(new RawAssetReader(std::move(state)));
#else
    (void)location;
    if (error != nullptr) {
        *error = "Parcel asset runtime is unavailable";
    }
    return nullptr;
#endif
}

const void* AssetService::readyAsset(AssetHandle handle) const noexcept {
    return impl_->readyAsset(handle);
}

AssetKind AssetService::assetKind(AssetHandle handle) const noexcept {
    return impl_->assetKind(handle);
}

AssetState AssetService::state(AssetHandle handle) const noexcept { return impl_->state(handle); }

bool AssetService::ready(AssetHandle handle) const noexcept {
    return state(handle) == AssetState::Ready;
}

std::span<const std::byte> AssetService::bytes(AssetHandle handle) const noexcept {
    return impl_->bytes(handle);
}

bool AssetService::readAnimationClip(AssetHandle handle, AnimationClipData& out,
                                     std::string* error) const {
    return impl_->readAnimationClip(handle, out, error);
}

void AssetService::release(AssetHandle handle) noexcept { impl_->release(handle); }

std::vector<AssetInfo> AssetService::assets() const { return impl_->assets(); }

std::vector<AssetDependency> AssetService::dependencies(std::string_view location) const {
    return impl_->dependencies(location);
}

std::optional<AssetInfo> AssetService::find(std::string_view location) const {
    return impl_->find(location);
}

std::optional<AssetInfo> AssetService::findByGuid(AssetGuid guid) const {
    return impl_->findByGuid(guid);
}

bool AssetService::mountLanguagePack(const LanguagePackMount& mount, std::string* error) {
    return impl_->mountLanguagePack(mount, error);
}

bool AssetService::unmountLanguagePack(std::string_view locale, std::string* error) {
    return impl_->unmountLanguagePack(locale, error);
}

bool AssetService::setActiveLanguagePack(std::string_view locale) {
    return impl_->setActiveLanguagePack(locale);
}

std::string_view AssetService::activeLanguagePack() const noexcept {
    return impl_->activeLanguagePack();
}

std::vector<LanguagePackMount> AssetService::mountedLanguagePacks() const {
    return impl_->mountedLanguagePacks();
}

std::size_t AssetService::handleCount() const noexcept { return impl_->handleCount(); }

bool AssetService::leaks() const { return impl_->leaks(); }

std::string AssetService::leakReport() const { return impl_->leakReport(); }

} // namespace hbn::asset
