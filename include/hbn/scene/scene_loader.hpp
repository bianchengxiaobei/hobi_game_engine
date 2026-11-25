#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/scene/scene_settings.hpp>

namespace hbn {

class World;

namespace scene {

inline constexpr std::uint16_t kSceneFormatVersion = 1;

using SceneMigrationFn = bool (*)(std::span<const std::byte> input, std::vector<std::byte>& output,
                                  std::string* error);

bool registerSceneMigration(std::uint16_t fromVersion, std::uint16_t toVersion,
                            SceneMigrationFn apply);

struct SceneLoadStats {
    std::size_t entities = 0;
    std::size_t components = 0;
    std::size_t skippedComponents = 0;
};

class SceneData {
  public:
    SceneData();
    ~SceneData();

    SceneData(const SceneData&) = delete;
    SceneData& operator=(const SceneData&) = delete;
    SceneData(SceneData&&) noexcept;
    SceneData& operator=(SceneData&&) noexcept;

    SceneSettingsReferences settings() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    friend class SceneLoader;
    friend class SceneWriter;
    friend class Prefab;

    void* nativeScene() noexcept;
    const void* nativeScene() const noexcept;
};

class SceneLoader {
  public:
    static bool decode(std::span<const std::byte> bytes, SceneData& out,
                       std::string* error = nullptr);
    static bool load(const asset::AssetService& assets, asset::AssetHandle handle, SceneData& out,
                     std::string* error = nullptr);

    bool instantiate(const SceneData& scene, World& world, std::string* error = nullptr,
                     SceneLoadStats* stats = nullptr);
};

} // namespace scene
} // namespace hbn
