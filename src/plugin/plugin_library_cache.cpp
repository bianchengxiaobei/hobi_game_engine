#include <hbn/plugin/plugin_library_cache.hpp>

#include "utf8_path.hpp"

#include <filesystem>
#include <string>
#include <utility>

#include <hbn/platform/dynamic_library.hpp>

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

} // namespace

PluginLibrary::PluginLibrary(std::unique_ptr<platform::IDynamicLibrary> library,
                             const HbnPluginDescV1* descriptor, std::string path)
    : library_(std::move(library)), descriptor_(descriptor), path_(std::move(path)) {}

PluginLibrary::~PluginLibrary() {
    if (library_) {
        library_->unload();
    }
}

const HbnPluginDescV1* PluginLibrary::descriptor() const noexcept { return descriptor_; }

std::string_view PluginLibrary::path() const noexcept { return path_; }

void* PluginLibrary::symbol(std::string_view name) const {
    return library_ ? library_->symbol(name) : nullptr;
}

void PluginLibrary::acquireHostRef() noexcept { ++hostRefs_; }

void PluginLibrary::releaseHostRef() noexcept {
    if (hostRefs_ > 0) {
        --hostRefs_;
    }
}

std::size_t PluginLibrary::hostRefs() const noexcept { return hostRefs_; }

void PluginLibrary::setSticky(const bool sticky) noexcept { sticky_ = sticky; }

bool PluginLibrary::sticky() const noexcept { return sticky_; }

PluginLibraryCache& PluginLibraryCache::instance() {
    static PluginLibraryCache cache;
    return cache;
}

Result<std::shared_ptr<PluginLibrary>> PluginLibraryCache::acquire(std::string_view path) {
    const std::string normalized = normalizePath(path);
    if (normalized.empty()) {
        return Result<std::shared_ptr<PluginLibrary>>::failure("plugin path is empty");
    }

    const auto existing = libraries_.find(normalized);
    if (existing != libraries_.end()) {
        return Result<std::shared_ptr<PluginLibrary>>::success(existing->second);
    }

    std::unique_ptr<platform::IDynamicLibrary> library = platform::createDynamicLibrary();
    if (!library) {
        return Result<std::shared_ptr<PluginLibrary>>::failure(
            "dynamic library loading is unavailable");
    }

    std::string error;
    if (!library->load(normalized, &error)) {
        return Result<std::shared_ptr<PluginLibrary>>::failure(
            error.empty() ? "failed to load plugin library" : error);
    }

    using DescriptorFn = const HbnPluginDescV1* (*)();
    const auto descriptorFn = reinterpret_cast<DescriptorFn>(library->symbol("hbn_plugin_desc_v1"));
    if (descriptorFn == nullptr) {
        library->unload();
        return Result<std::shared_ptr<PluginLibrary>>::failure(
            "plugin does not export hbn_plugin_desc_v1");
    }

    const HbnPluginDescV1* descriptor = descriptorFn();
    if (descriptor == nullptr) {
        library->unload();
        return Result<std::shared_ptr<PluginLibrary>>::failure("plugin descriptor is null");
    }
    if (descriptor->struct_size < sizeof(HbnPluginDescV1)) {
        library->unload();
        return Result<std::shared_ptr<PluginLibrary>>::failure("plugin descriptor is too small");
    }

    std::shared_ptr<PluginLibrary> pluginLibrary(
        new PluginLibrary(std::move(library), descriptor, normalized));
    libraries_.emplace(normalized, pluginLibrary);
    return Result<std::shared_ptr<PluginLibrary>>::success(std::move(pluginLibrary));
}

bool PluginLibraryCache::purge(std::string_view path) {
    const std::string normalized = normalizePath(path);
    const auto it = libraries_.find(normalized);
    if (it == libraries_.end() || it->second->hostRefs() != 0) {
        return false;
    }
    libraries_.erase(it);
    return true;
}

void PluginLibraryCache::clear() {
    for (auto it = libraries_.begin(); it != libraries_.end();) {
        if (it->second->hostRefs() == 0) {
            it = libraries_.erase(it);
        } else {
            ++it;
        }
    }
}

std::size_t PluginLibraryCache::size() const noexcept { return libraries_.size(); }

std::optional<PluginLibraryInfo> PluginLibraryCache::find(std::string_view path) const {
    const auto it = libraries_.find(normalizePath(path));
    if (it == libraries_.end()) {
        return std::nullopt;
    }
    return PluginLibraryInfo{
        std::string(it->second->path()),
        it->second->hostRefs(),
        it->second->sticky(),
        true,
    };
}

std::vector<PluginLibraryInfo> PluginLibraryCache::usage() const {
    std::vector<PluginLibraryInfo> result;
    result.reserve(libraries_.size());
    for (const auto& [path, library] : libraries_) {
        result.push_back(PluginLibraryInfo{
            path,
            library->hostRefs(),
            library->sticky(),
            true,
        });
    }
    return result;
}

} // namespace hbn::plugin
