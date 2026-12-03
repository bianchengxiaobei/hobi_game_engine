#include <hbn/plugin/plugin_manager.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include <hbn/core/log.hpp>
#include <hbn/plugin/plugin_library_cache.hpp>
#include <hbn/world/world.hpp>

#include "plugin_manifest.hpp"
#include "utf8_path.hpp"

namespace hbn::plugin {
namespace {

std::string normalizePath(std::string_view path) {
    if (path.empty()) {
        return {};
    }
    std::error_code error;
    const std::filesystem::path absolute = std::filesystem::absolute(utf8::fromString(path), error);
    if (error) {
        return std::string(path);
    }
    return utf8::toString(absolute.lexically_normal());
}

std::vector<std::string> readDependencies(const HbnPluginDescV1* desc) {
    std::vector<std::string> dependencies;
    if (desc == nullptr || desc->dependencies == nullptr) {
        return dependencies;
    }
    for (const char* const* dependency = desc->dependencies; *dependency != nullptr; ++dependency) {
        if (**dependency != '\0') {
            dependencies.emplace_back(*dependency);
        }
    }
    return dependencies;
}

} // namespace

struct PluginManager::Impl {
    enum class RequestKind : std::uint8_t { Load, Unload, Reload, SetEnabled };

    struct Request {
        RequestKind kind = RequestKind::Load;
        std::string value;
        bool enabled = true;
    };

    struct Entry {
        std::string path;
        bool enabled = true;
        PluginInfo info;
        PluginState state = PluginState::Unloaded;
        std::string lastError;
        PluginStats stats;
        PluginStats leakedAfterUnload;
        std::vector<ForeignComponentAllocation> componentAllocations;
        std::vector<ForeignComponentAllocation> leakedAllocations;
        std::unique_ptr<PluginHost> host;
    };

    explicit Impl(World& worldRef) : world(worldRef) {}
    ~Impl() { shutdown(true); }

    Entry* findByPath(std::string_view path) {
        const std::string normalized = normalizePath(path);
        for (const auto& entry : entries) {
            if (entry->path == normalized) {
                return entry.get();
            }
        }
        return nullptr;
    }

    Entry* findByName(std::string_view name) {
        for (const auto& entry : entries) {
            if (!entry->info.name.empty() && entry->info.name == name) {
                return entry.get();
            }
        }
        return nullptr;
    }

    static bool isQuarantined(const Entry& entry) {
        return entry.host != nullptr && entry.host->detachFailed();
    }

    Entry& ensureEntry(std::string_view path) {
        const std::string normalized = normalizePath(path);
        if (Entry* existing = findByPath(normalized); existing != nullptr) {
            return *existing;
        }
        auto entry = std::make_unique<Entry>();
        entry->path = normalized;
        entries.push_back(std::move(entry));
        return *entries.back();
    }

    void settleFailure(Entry& entry) {
        if (!entry.host || !entry.host->failed() || entry.state == PluginState::Failed) {
            return;
        }
        entry.state = PluginState::Failed;
        entry.lastError = entry.host->lastError();
        entry.enabled = false;
        entry.host->stopSystems();
        entry.stats = entry.host->stats();
        HBN_LOG_ERROR("plugin") << "disabled after failure: " << entry.info.name << ": "
                                << entry.lastError;
    }

    void removeOwners(std::string_view name) {
        for (auto it = componentOwners.begin(); it != componentOwners.end();) {
            if (it->second == name) {
                it = componentOwners.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = assetOwners.begin(); it != assetOwners.end();) {
            if (it->second == name) {
                it = assetOwners.erase(it);
            } else {
                ++it;
            }
        }
    }

    Result<void> resolveMetadata(Entry& entry) {
        Result<std::shared_ptr<PluginLibrary>> acquired =
            PluginLibraryCache::instance().acquire(entry.path);
        if (!acquired) {
            entry.state = PluginState::Failed;
            entry.lastError = acquired.error();
            return Result<void>::failure(entry.lastError);
        }

        const HbnPluginDescV1* desc = acquired.value()->descriptor();
        if (desc == nullptr || desc->name == nullptr || *desc->name == '\0') {
            entry.state = PluginState::Failed;
            entry.lastError = "plugin has no name";
            return Result<void>::failure(entry.lastError);
        }

        entry.info.path = entry.path;
        entry.info.name = desc->name;
        entry.info.version = desc->version != nullptr ? desc->version : "";
        entry.info.apiVersion = desc->api_version;
        entry.info.dependencies = readDependencies(desc);

        for (const auto& other : entries) {
            if (other.get() == &entry) {
                continue;
            }
            if (!other->info.name.empty() && other->info.name == entry.info.name) {
                entry.state = PluginState::Failed;
                entry.lastError = "duplicate plugin name: " + entry.info.name;
                return Result<void>::failure(entry.lastError);
            }
        }

        return Result<void>::success();
    }

    Result<void> resolveAllMetadata(bool requireEnabled) {
        for (const auto& entry : entries) {
            if (entry->path.empty()) {
                continue;
            }
            if (requireEnabled && !entry->enabled) {
                continue;
            }
            Result<void> resolved = resolveMetadata(*entry);
            if (!resolved && requireEnabled && entry->enabled) {
                return resolved;
            }
        }
        return Result<void>::success();
    }

    Result<void> loadEntry(Entry& entry, std::unordered_set<std::string>& stack) {
        if (isQuarantined(entry)) {
            entry.state = PluginState::Failed;
            entry.lastError = "plugin is quarantined after detach failure";
            return Result<void>::failure(entry.lastError);
        }
        if (entry.state == PluginState::Active) {
            return Result<void>::success();
        }
        if (entry.state == PluginState::Suspended) {
            if (!entry.host) {
                entry.state = PluginState::Failed;
                entry.lastError = "suspended plugin has no host";
                return Result<void>::failure(entry.lastError);
            }
            Result<void> resumed = entry.host->resume();
            if (!resumed) {
                entry.state = PluginState::Failed;
                entry.lastError = resumed.error();
                return resumed;
            }
            entry.state = PluginState::Active;
            entry.stats = entry.host->stats();
            entry.lastError.clear();
            return Result<void>::success();
        }
        if (entry.path.empty()) {
            entry.state = PluginState::Failed;
            entry.lastError = "plugin path is empty";
            return Result<void>::failure(entry.lastError);
        }
        if (!entry.enabled) {
            entry.state = PluginState::Failed;
            entry.lastError = "plugin is disabled";
            return Result<void>::failure(entry.lastError);
        }
        if (entry.info.name.empty()) {
            Result<void> resolved = resolveMetadata(entry);
            if (!resolved) {
                return resolved;
            }
        }
        if (stack.contains(entry.path)) {
            entry.state = PluginState::Failed;
            entry.lastError = "plugin dependency cycle at " + entry.path;
            return Result<void>::failure(entry.lastError);
        }
        stack.insert(entry.path);

        const auto finish = [&stack, &entry](Result<void> result) {
            stack.erase(entry.path);
            return result;
        };

        for (const std::string& dependencyName : entry.info.dependencies) {
            Entry* dependency = findByName(dependencyName);
            if (dependency == nullptr) {
                entry.state = PluginState::Failed;
                entry.lastError = "missing plugin dependency: " + dependencyName;
                return finish(Result<void>::failure(entry.lastError));
            }
            if (!dependency->enabled) {
                entry.state = PluginState::Failed;
                entry.lastError = "disabled plugin dependency: " + dependencyName;
                return finish(Result<void>::failure(entry.lastError));
            }
            Result<void> dependencyResult = loadEntry(*dependency, stack);
            if (!dependencyResult) {
                entry.state = PluginState::Failed;
                entry.lastError =
                    "dependency " + dependencyName + " failed: " + dependencyResult.error();
                return finish(Result<void>::failure(entry.lastError));
            }
        }

        Result<std::shared_ptr<PluginLibrary>> acquired =
            PluginLibraryCache::instance().acquire(entry.path);
        if (!acquired) {
            entry.state = PluginState::Failed;
            entry.lastError = acquired.error();
            return finish(Result<void>::failure(entry.lastError));
        }

        entry.state = PluginState::Loading;
        const std::string pluginName = entry.info.name;
        auto host = std::make_unique<PluginHost>(world);
        host->setLimits(limits);
        host->setComponentTypeValidator([this, pluginName](std::uint64_t typeId, std::string_view) {
            return componentOwners.emplace(typeId, pluginName).second;
        });
        host->setAssetTypeValidator([this, pluginName](std::string_view typeName) {
            return assetOwners.emplace(std::string(typeName), pluginName).second;
        });

        Result<void> attached = host->attach(std::move(acquired.value()));
        if (!attached) {
            removeOwners(pluginName);
            entry.state = PluginState::Failed;
            entry.lastError = attached.error();
            return finish(Result<void>::failure(entry.lastError));
        }
        if (host->failed()) {
            const std::string reason = host->lastError();
            host->unload();
            removeOwners(pluginName);
            entry.state = PluginState::Failed;
            entry.lastError = reason;
            return finish(Result<void>::failure(entry.lastError));
        }

        entry.host = std::move(host);
        entry.state = PluginState::Active;
        entry.stats = entry.host->stats();
        entry.leakedAfterUnload = {};
        entry.lastError.clear();
        stack.erase(entry.path);
        return Result<void>::success();
    }

    void unloadEntry(Entry& entry, bool purgeLibrary) {
        bool quarantined = false;
        if (entry.host) {
            if (!isQuarantined(entry)) {
                entry.host->unload();
            }
            quarantined = isQuarantined(entry);
            const PluginStats remaining = entry.host->stats();
            if (quarantined) {
                entry.leakedAfterUnload = remaining;
                entry.leakedAllocations = entry.host->componentAllocations();
                entry.host->stopSystems();
            } else if (remaining.entities != 0 || remaining.componentTypes != 0 ||
                       remaining.componentBytes != 0 || remaining.systems != 0 ||
                       remaining.assets != 0 || remaining.assetTypes != 0) {
                entry.leakedAfterUnload = remaining;
                entry.leakedAllocations = entry.host->componentAllocations();
            } else {
                entry.leakedAfterUnload = {};
                entry.leakedAllocations.clear();
            }
            if (!quarantined) {
                entry.host.reset();
            }
        }
        if (!quarantined) {
            removeOwners(entry.info.name);
        }
        entry.stats = quarantined && entry.host ? entry.host->stats() : PluginStats{};
        if (quarantined) {
            entry.state = PluginState::Failed;
            entry.lastError = "plugin detach failed; library retained";
            HBN_LOG_ERROR("plugin") << "quarantined after detach failure: " << entry.info.name
                                    << ": " << entry.lastError;
        } else {
            entry.state = PluginState::Unloaded;
            entry.lastError.clear();
        }
        if (purgeLibrary && !quarantined && !entry.path.empty()) {
            PluginLibraryCache::instance().purge(entry.path);
        }
    }

    void processRequest(const Request& request) {
        switch (request.kind) {
        case RequestKind::Load: {
            Entry* entry = findByPath(request.value);
            if (entry == nullptr) {
                entry = &ensureEntry(request.value);
            }
            entry->enabled = true;
            std::unordered_set<std::string> stack;
            (void)loadEntry(*entry, stack);
            break;
        }
        case RequestKind::Unload: {
            Entry* entry = findByName(request.value);
            if (entry != nullptr) {
                unloadEntry(*entry, true);
            }
            break;
        }
        case RequestKind::Reload: {
            Entry* entry = findByName(request.value);
            if (entry != nullptr) {
                unloadEntry(*entry, true);
                if (isQuarantined(*entry)) {
                    break;
                }
                if (!entry->path.empty()) {
                    if (const std::optional<PluginLibraryInfo> library =
                            PluginLibraryCache::instance().find(entry->path)) {
                        entry->state = PluginState::Unloaded;
                        entry->enabled = false;
                        entry->lastError = "plugin reload busy: DLL still referenced by " +
                                           std::to_string(library->hostRefs) + " host(s)";
                        HBN_LOG_WARN("plugin") << entry->lastError << ": " << entry->info.name;
                        break;
                    }
                }
                entry->enabled = true;
                std::unordered_set<std::string> stack;
                (void)loadEntry(*entry, stack);
            }
            break;
        }
        case RequestKind::SetEnabled: {
            Entry* entry = findByName(request.value);
            if (entry == nullptr) {
                break;
            }
            entry->enabled = request.enabled;
            if (!request.enabled) {
                unloadEntry(*entry, true);
            } else {
                std::unordered_set<std::string> stack;
                (void)loadEntry(*entry, stack);
            }
            break;
        }
        }
    }

    void shutdown(bool keepLibraries) {
        pending.clear();
        for (const auto& entry : entries) {
            bool quarantined = false;
            const bool alreadyQuarantined = isQuarantined(*entry);
            if (entry->host) {
                if (!alreadyQuarantined) {
                    entry->host->unload();
                }
                quarantined = isQuarantined(*entry);
                if (quarantined) {
                    entry->leakedAfterUnload = entry->host->stats();
                    entry->leakedAllocations = entry->host->componentAllocations();
                    entry->host->stopSystems();
                    if (!alreadyQuarantined) {
                        HBN_LOG_ERROR("plugin")
                            << "quarantined at shutdown after detach failure: " << entry->info.name;
                    }
                } else {
                    entry->host.reset();
                }
            }
            if (!quarantined) {
                removeOwners(entry->info.name);
            }
            entry->state = quarantined ? PluginState::Failed : PluginState::Unloaded;
            entry->stats = quarantined && entry->host ? entry->host->stats() : PluginStats{};
            if (!keepLibraries && !quarantined && !entry->path.empty()) {
                PluginLibraryCache::instance().purge(entry->path);
            }
        }
    }

    World& world;
    PluginLimits limits;
    std::vector<std::unique_ptr<Entry>> entries;
    std::unordered_map<std::uint64_t, std::string> componentOwners;
    std::unordered_map<std::string, std::string> assetOwners;
    std::vector<Request> pending;
};

PluginManager::PluginManager(World& world) : impl_(std::make_unique<Impl>(world)) {}

PluginManager::~PluginManager() = default;

Result<void> PluginManager::discover(std::string_view manifestPath) {
    if (manifestPath.empty()) {
        return Result<void>::failure("plugin manifest path is empty");
    }

    std::ifstream input{std::string(manifestPath), std::ios::binary};
    if (!input) {
        return Result<void>::failure("could not read plugin manifest: " +
                                     std::string(manifestPath));
    }
    std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (text.size() > 4u * 1024u * 1024u) {
        return Result<void>::failure("plugin manifest is too large");
    }

    Result<std::vector<detail::ManifestPlugin>> parsed = detail::parsePluginManifest(text);
    if (!parsed) {
        return Result<void>::failure(parsed.error());
    }

    const std::filesystem::path manifest = utf8::fromString(manifestPath);
    const std::filesystem::path parent = manifest.parent_path();
    for (const detail::ManifestPlugin& plugin : parsed.value()) {
        std::filesystem::path path = utf8::fromString(plugin.path);
        if (path.is_relative() && !parent.empty()) {
            path = parent / path;
        }
        Impl::Entry& entry = impl_->ensureEntry(utf8::toString(path));
        entry.enabled = plugin.enabled;
    }
    return Result<void>::success();
}

Result<void> PluginManager::load(std::string_view path) {
    if (path.empty()) {
        return Result<void>::failure("plugin path is empty");
    }
    (void)impl_->resolveAllMetadata(false);
    Impl::Entry& entry = impl_->ensureEntry(path);
    entry.enabled = true;
    std::unordered_set<std::string> stack;
    return impl_->loadEntry(entry, stack);
}

Result<void> PluginManager::loadEnabled() {
    Result<void> metadata = impl_->resolveAllMetadata(true);
    if (!metadata) {
        return metadata;
    }
    for (const auto& entry : impl_->entries) {
        if (!entry->enabled || entry->path.empty()) {
            continue;
        }
        std::unordered_set<std::string> stack;
        Result<void> loaded = impl_->loadEntry(*entry, stack);
        if (!loaded) {
            return loaded;
        }
    }
    return Result<void>::success();
}

bool PluginManager::requestLoad(std::string_view path) {
    if (path.empty()) {
        return false;
    }
    if (const Impl::Entry* existing = impl_->findByPath(path);
        existing != nullptr && Impl::isQuarantined(*existing)) {
        return false;
    }
    Impl::Request request;
    request.kind = Impl::RequestKind::Load;
    request.value = normalizePath(path);
    impl_->pending.push_back(std::move(request));
    return true;
}

bool PluginManager::requestUnload(std::string_view name) {
    const Impl::Entry* entry = impl_->findByName(name);
    if (entry == nullptr || Impl::isQuarantined(*entry)) {
        return false;
    }
    Impl::Request request;
    request.kind = Impl::RequestKind::Unload;
    request.value = std::string(name);
    impl_->pending.push_back(std::move(request));
    return true;
}

bool PluginManager::requestReload(std::string_view name) {
    const Impl::Entry* entry = impl_->findByName(name);
    if (entry == nullptr || Impl::isQuarantined(*entry)) {
        return false;
    }
    Impl::Request request;
    request.kind = Impl::RequestKind::Reload;
    request.value = std::string(name);
    impl_->pending.push_back(std::move(request));
    return true;
}

bool PluginManager::requestSetEnabled(std::string_view name, bool enabled) {
    const Impl::Entry* entry = impl_->findByName(name);
    if (entry == nullptr || Impl::isQuarantined(*entry)) {
        return false;
    }
    Impl::Request request;
    request.kind = Impl::RequestKind::SetEnabled;
    request.value = std::string(name);
    request.enabled = enabled;
    impl_->pending.push_back(std::move(request));
    return true;
}

void PluginManager::beginFrame() {
    std::vector<Impl::Request> pending = std::move(impl_->pending);
    impl_->pending.clear();
    for (const Impl::Request& request : pending) {
        impl_->processRequest(request);
    }
    for (const auto& entry : impl_->entries) {
        impl_->settleFailure(*entry);
    }
}

void PluginManager::endFrame() {}

void PluginManager::setLimits(const PluginLimits& limits) {
    impl_->limits = limits;
    for (const auto& entry : impl_->entries) {
        if (entry->host) {
            entry->host->setLimits(limits);
        }
    }
}

const PluginLimits& PluginManager::limits() const noexcept { return impl_->limits; }

void PluginManager::suspendAll() {
    for (const auto& entry : impl_->entries) {
        impl_->settleFailure(*entry);
        if (entry->state != PluginState::Active || !entry->host) {
            continue;
        }
        Result<void> suspended = entry->host->suspend();
        if (!suspended) {
            entry->state = PluginState::Failed;
            entry->lastError = suspended.error();
            continue;
        }
        entry->state = PluginState::Suspended;
        entry->stats = entry->host->stats();
        impl_->removeOwners(entry->info.name);
    }
}

void PluginManager::resumeAll() {
    for (const auto& entry : impl_->entries) {
        impl_->settleFailure(*entry);
        if (entry->state != PluginState::Suspended || !entry->host) {
            continue;
        }
        Result<void> resumed = entry->host->resume();
        if (!resumed) {
            entry->state = PluginState::Failed;
            entry->lastError = resumed.error();
            continue;
        }
        entry->state = PluginState::Active;
        entry->stats = entry->host->stats();
        entry->lastError.clear();
    }
}

void PluginManager::shutdown(bool keepLibraries) { impl_->shutdown(keepLibraries); }

std::vector<PluginStatus> PluginManager::statuses() const {
    std::vector<PluginStatus> result;
    result.reserve(impl_->entries.size());
    for (const auto& entry : impl_->entries) {
        PluginStatus status;
        status.info = entry->info;
        status.info.path = entry->path;
        status.state = entry->state;
        status.enabled = entry->state == PluginState::Failed ? false : entry->enabled;
        status.lastError = entry->lastError;
        status.stats = entry->host ? entry->host->stats() : entry->stats;
        status.leakedAfterUnload = entry->leakedAfterUnload;
        status.componentAllocations =
            entry->host ? entry->host->componentAllocations() : entry->componentAllocations;
        status.leakedAllocations = entry->leakedAllocations;
        status.limits = impl_->limits;
        status.quarantined = Impl::isQuarantined(*entry);
        if (!entry->path.empty()) {
            if (const std::optional<PluginLibraryInfo> library =
                    PluginLibraryCache::instance().find(entry->path)) {
                status.hostRefs = library->hostRefs;
                status.sticky = library->sticky;
                status.libraryLoaded = library->loaded;
            }
        }
        result.push_back(std::move(status));
    }
    return result;
}

std::vector<std::string> PluginManager::enabledPaths() const {
    std::vector<std::string> paths;
    for (const auto& entry : impl_->entries) {
        if (entry->enabled && entry->state != PluginState::Failed && !entry->path.empty()) {
            paths.push_back(entry->path);
        }
    }
    return paths;
}

} // namespace hbn::plugin
