#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <hbn/asset/asset.hpp>
#include <hbn/core/ids.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_settings.hpp>
#include <hbn/scene/timeline_config.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/scene/video_components.hpp>

namespace hbn {

class CommandBuffer;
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

// A non-zero cellSlot maps every scene entity id to
// (cellSlot << 48) | localId. References between entities in the same scene are
// remapped; references to entities outside the scene keep their source ids for
// the streaming layer to resolve.
struct SceneLoadOptions {
    std::uint16_t cellSlot = 0;
};

struct ScenePrefabSourceRecord {
    PersistentId entity{};
    asset::AssetGuid guid{};
    PersistentId sourceId{};
    bool root = false;
};

struct SceneVfxEmitterRecord {
    PersistentId entity{};
    vfx::VfxEmitter emitter{};
};

struct SceneMaterialPropertyBlockRecord {
    PersistentId entity{};
    MaterialPropertyBlock block{};
};

struct SceneAnimationBlendTreeRecord {
    PersistentId entity{};
    AnimationBlendTree blendTree{};
};

struct SceneAnimationGraphRecord {
    PersistentId entity{};
    AnimationGraph graph{};
};

struct SceneAnimatorControllerRecord {
    PersistentId entity{};
    AnimatorController controller{};
};

struct SceneAnimationIKRecord {
    PersistentId entity{};
    AnimationRig rig{};
    AnimationFootIK foot{};
    AnimationHandIK hand{};
    AnimationLookAtIK lookAt{};
    bool hasRig = false;
    bool hasFoot = false;
    bool hasHand = false;
    bool hasLookAt = false;
};

struct SceneAnimationLODRecord {
    PersistentId entity{};
    AnimationLOD lod{};
};

struct SceneSpringBoneRecord {
    PersistentId entity{};
    SpringBone springBone{};
};

struct SceneSoftBodyRecord {
    PersistentId entity{};
    SoftBody softBody{};
};

struct SceneDestructibleRecord {
    PersistentId entity{};
    Destructible destructible{};
};

struct SceneVideoPlayerRecord {
    PersistentId entity{};
    VideoPlayer player{};
};

struct SceneTimelinePlayerConfigRecord {
    PersistentId entity{};
    TimelinePlayerConfig config{};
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
    std::size_t entityCount() const noexcept;
    PersistentId rootEntity() const noexcept;
    std::span<const ScenePrefabSourceRecord> prefabSources() const noexcept;
    std::span<const SceneVfxEmitterRecord> vfxEmitters() const noexcept;
    std::span<const SceneMaterialPropertyBlockRecord> materialPropertyBlocks() const noexcept;
    std::span<const SceneAnimationBlendTreeRecord> animationBlendTrees() const noexcept;
    std::span<const SceneAnimationGraphRecord> animationGraphs() const noexcept;
    std::span<const SceneAnimatorControllerRecord> animatorControllers() const noexcept;
    std::span<const SceneAnimationIKRecord> animationIKs() const noexcept;
    std::span<const SceneAnimationLODRecord> animationLODs() const noexcept;
    std::span<const SceneSpringBoneRecord> springBones() const noexcept;
    std::span<const SceneSoftBodyRecord> softBodies() const noexcept;
    std::span<const SceneDestructibleRecord> destructibles() const noexcept;
    std::span<const SceneVideoPlayerRecord> videoPlayers() const noexcept;
    std::span<const SceneTimelinePlayerConfigRecord> timelinePlayerConfigs() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    friend class SceneLoader;
    friend class SceneWriter;
    friend class Prefab;

    void* nativeScene() noexcept;
    const void* nativeScene() const noexcept;
    void setPrefabSources(std::vector<ScenePrefabSourceRecord> sources);
    void setVfxEmitters(std::vector<SceneVfxEmitterRecord> emitters);
    void setMaterialPropertyBlocks(std::vector<SceneMaterialPropertyBlockRecord> blocks);
    void setAnimationBlendTrees(std::vector<SceneAnimationBlendTreeRecord> blendTrees);
    void setAnimationGraphs(std::vector<SceneAnimationGraphRecord> graphs);
    void setAnimatorControllers(std::vector<SceneAnimatorControllerRecord> controllers);
    void setAnimationIKs(std::vector<SceneAnimationIKRecord> iks);
    void setAnimationLODs(std::vector<SceneAnimationLODRecord> lods);
    void setSpringBones(std::vector<SceneSpringBoneRecord> springBones);
    void setSoftBodies(std::vector<SceneSoftBodyRecord> softBodies);
    void setDestructibles(std::vector<SceneDestructibleRecord> destructibles);
    void setVideoPlayers(std::vector<SceneVideoPlayerRecord> players);
    void setTimelinePlayerConfigs(std::vector<SceneTimelinePlayerConfigRecord> configs);
};

class SceneDeferredCommit {
  public:
    SceneDeferredCommit();
    ~SceneDeferredCommit();
    SceneDeferredCommit(SceneDeferredCommit&&) noexcept;
    SceneDeferredCommit& operator=(SceneDeferredCommit&&) noexcept;
    SceneDeferredCommit(const SceneDeferredCommit&) = delete;
    SceneDeferredCommit& operator=(const SceneDeferredCommit&) = delete;

    std::size_t entityCount() const noexcept;
    std::size_t remaining() const noexcept;
    bool complete() const noexcept;
    SceneLoadStats stats() const noexcept;

    // Queues up to maxEntities entities (0 = no limit) and stops decoding once
    // maxMs elapses (0 = no time limit), always making progress when entities
    // remain; queueing the decoded slice is outside the time limit.
    // The batch references the SceneData passed to beginDeferred; that scene
    // must outlive the batch. IDs queued by this call are appended to
    // createdEntities; on failure the caller must destroy IDs accumulated from
    // earlier calls.
    bool commit(World& world, CommandBuffer& commands, std::uint32_t maxEntities, double maxMs,
                std::vector<PersistentId>* createdEntities = nullptr, std::string* error = nullptr);

  private:
    friend class SceneLoader;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

class SceneLoader {
  public:
    static bool decode(std::span<const std::byte> bytes, SceneData& out,
                       std::string* error = nullptr);
    static bool load(const asset::AssetService& assets, asset::AssetHandle handle, SceneData& out,
                     std::string* error = nullptr);
    // Applies engine-only metadata (prefab sources, VFX emitters, material
    // property blocks, animation blend trees/graphs/controllers/IK/LOD, spring bones,
    // video players, and timeline configs) encoded by SceneWriter::encodeMetadata to a
    // decoded scene.
    static bool applyMetadata(std::span<const std::byte> metadata, SceneData& out,
                              std::string* error = nullptr);

    bool instantiate(const SceneData& scene, World& world, std::string* error = nullptr,
                     SceneLoadStats* stats = nullptr);
    bool instantiate(const SceneData& scene, World& world, const SceneLoadOptions& options,
                     std::string* error = nullptr, SceneLoadStats* stats = nullptr);

    // Starts an incremental deferred instantiation. Staging entities are created
    // lazily; base components are written directly to the target at flush while
    // decoded content components are transferred from staging. The scene must
    // outlive the batch.
    bool beginDeferred(const SceneData& scene, const SceneLoadOptions& options,
                       SceneDeferredCommit& out, std::string* error = nullptr);

    // Queues entity creation/components on the target world's command buffer.
    // Entities become visible after CommandBuffer::flush at EndFrame. When
    // createdEntities is non-null it receives the queued entity ids so callers
    // can track them before the flush.
    bool instantiateDeferred(const SceneData& scene, World& world, CommandBuffer& commands,
                             std::string* error = nullptr, SceneLoadStats* stats = nullptr,
                             std::vector<PersistentId>* createdEntities = nullptr);
    bool instantiateDeferred(const SceneData& scene, World& world, CommandBuffer& commands,
                             const SceneLoadOptions& options, std::string* error = nullptr,
                             SceneLoadStats* stats = nullptr,
                             std::vector<PersistentId>* createdEntities = nullptr);
};

} // namespace scene
} // namespace hbn
