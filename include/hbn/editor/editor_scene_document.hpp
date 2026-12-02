#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/ids.hpp>
#include <hbn/scene/scene_settings.hpp>

namespace hbn {

class World;

namespace asset {
class AssetService;
}

namespace platform {
class IFileSystem;
}

} // namespace hbn

namespace hbn::editor {

struct SceneDescribeOptions {
    std::string filter;
    std::size_t offset = 0;
    // Zero means no limit.
    std::size_t limit = 0;
    bool includeComponents = true;
};

struct SceneEntityDescription {
    hbn::PersistentId id{};
    hbn::PersistentId parent{};
    std::string name;
    int depth = 0;
    bool disabled = false;
    std::vector<hbn::PersistentId> children;
    std::vector<std::string> components;
};

struct SceneDescription {
    std::string path;
    std::size_t totalEntities = 0;
    std::size_t offset = 0;
    std::size_t limit = 0;
    std::vector<SceneEntityDescription> entities;
    scene::SceneSettingsReferences settings;
};

enum class SceneIssueSeverity : std::uint8_t { Warning, Error };

struct SceneValidationIssue {
    SceneIssueSeverity severity = SceneIssueSeverity::Error;
    std::string code;
    std::string message;
    hbn::PersistentId entity{};
};

struct SceneValidationReport {
    std::vector<SceneValidationIssue> issues;

    bool ok() const noexcept;
    std::size_t errorCount() const noexcept;
    std::size_t warningCount() const noexcept;
};

// Owns one editable scene world and its scene-level settings. Load and save are
// transactional: a failed load leaves the previous document untouched, and save
// writes through a temporary file before replacing the target. The asset service
// passed to load(path, assets, ...) must outlive the document.
class SceneDocument {
  public:
    SceneDocument();
    ~SceneDocument();

    SceneDocument(const SceneDocument&) = delete;
    SceneDocument& operator=(const SceneDocument&) = delete;
    SceneDocument(SceneDocument&&) noexcept;
    SceneDocument& operator=(SceneDocument&&) noexcept;

    void createNew();

    bool load(std::string_view path, const asset::AssetService& assets,
              std::string* error = nullptr);
    bool load(std::string_view path, std::string* error = nullptr);
    bool load(std::string_view path, platform::IFileSystem& files,
              const asset::AssetService& assets, std::string* error = nullptr);
    bool load(std::string_view path, platform::IFileSystem& files, std::string* error = nullptr);

    bool save(std::string_view path, std::string* error = nullptr);
    bool save(std::string_view path, platform::IFileSystem& files, std::string* error = nullptr);

    hbn::World& world() noexcept;
    const hbn::World& world() const noexcept;
    scene::SceneSettingsReferences& settings() noexcept;
    const scene::SceneSettingsReferences& settings() const noexcept;
    const std::string& path() const noexcept;

    // Advances the world id allocator past the highest id currently present.
    void resetIds() noexcept;

    SceneDescription describe(const SceneDescribeOptions& options = {}) const;

    bool validate(SceneValidationReport& report) const;
    bool validate(const asset::AssetService& assets, SceneValidationReport& report) const;

  private:
    bool loadInternal(std::string_view path, platform::IFileSystem& files,
                      const asset::AssetService* assets, std::string* error);
    bool saveInternal(std::string_view path, platform::IFileSystem& files, std::string* error);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::editor
