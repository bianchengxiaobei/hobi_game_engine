#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/plugin/abi.h>

namespace hbn::platform {
class IDynamicLibrary;
}

namespace hbn::plugin {

struct PluginLibraryInfo {
    std::string path;
    std::size_t hostRefs = 0;
    bool sticky = false;
    bool loaded = false;
};

class PluginLibrary {
  public:
    ~PluginLibrary();

    PluginLibrary(const PluginLibrary&) = delete;
    PluginLibrary& operator=(const PluginLibrary&) = delete;
    PluginLibrary(PluginLibrary&&) = delete;
    PluginLibrary& operator=(PluginLibrary&&) = delete;

    const HbnPluginDescV1* descriptor() const noexcept;
    std::string_view path() const noexcept;
    void* symbol(std::string_view name) const;

    void acquireHostRef() noexcept;
    void releaseHostRef() noexcept;
    std::size_t hostRefs() const noexcept;
    void setSticky(bool sticky) noexcept;
    bool sticky() const noexcept;

  private:
    friend class PluginLibraryCache;

    PluginLibrary(std::unique_ptr<platform::IDynamicLibrary> library,
                  const HbnPluginDescV1* descriptor, std::string path);

    std::unique_ptr<platform::IDynamicLibrary> library_;
    const HbnPluginDescV1* descriptor_ = nullptr;
    std::string path_;
    std::size_t hostRefs_ = 0;
    bool sticky_ = false;
};

class PluginLibraryCache {
  public:
    static PluginLibraryCache& instance();

    Result<std::shared_ptr<PluginLibrary>> acquire(std::string_view path);
    bool purge(std::string_view path);
    void clear();
    std::size_t size() const noexcept;
    std::optional<PluginLibraryInfo> find(std::string_view path) const;
    std::vector<PluginLibraryInfo> usage() const;

  private:
    PluginLibraryCache() = default;
    PluginLibraryCache(const PluginLibraryCache&) = delete;
    PluginLibraryCache& operator=(const PluginLibraryCache&) = delete;

    std::unordered_map<std::string, std::shared_ptr<PluginLibrary>> libraries_;
};

} // namespace hbn::plugin
