#include "asset_scene.hpp"
#include <hbn/animation/animation.hpp>
#include <hbn/core/log.hpp>
#include <hbn/core/profile.hpp>
#include <hbn/render/ecs_bridge.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/render_submit.hpp>
#include <hbn/render/transform.hpp>
#include <hbn/scene/animator.hpp>
#include <hbn/scene/camera_pipeline.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/planar_light_resolve.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_resolve.hpp>
#include <hbn/scene/sprite_resolve.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/vfx/vfx.hpp>
#include <hbn/world/world.hpp>

#include <tracy/Tracy.hpp>

#if defined(HBN_GAME_HAS_ANIM_IMPORT)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace hbn::game {

using hbn::asset::AssetConfig;
using hbn::asset::AssetInfo;
using hbn::asset::AssetState;

namespace {

bool isGpuVfxAsset(const std::string& path) {
    return path.size() >= 5 && path.compare(path.size() - 5, 5, ".vfxb") == 0;
}

class UpdateTimer {
  public:
    UpdateTimer(double& lastMs, double& maxMs) : lastMs_(lastMs), maxMs_(maxMs) {}

    ~UpdateTimer() {
        const double elapsedMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_)
                .count();
        lastMs_ = elapsedMs;
        maxMs_ = std::max(maxMs_, elapsedMs);
    }

  private:
    std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
    double& lastMs_;
    double& maxMs_;
};

#if defined(HBN_GAME_HAS_ANIM_IMPORT)

bool loadAnimationClipData(hbn::asset::AssetService& service, const hbn::asset::AssetGuid& guid,
                           hbn::asset::AnimationClipData& out, std::string* error) {
    const std::optional<hbn::asset::AssetInfo> info = service.findByGuid(guid);
    if (!info || info->type != "AnimationClipAsset") {
        if (error != nullptr) {
            *error = "animation clip is not an AnimationClipAsset";
        }
        return false;
    }
    const hbn::asset::AssetHandle handle =
        service.load(info->address, hbn::asset::AssetKind::AnimationClip);
    if (!handle.valid()) {
        if (error != nullptr) {
            *error = "animation clip asset could not be loaded";
        }
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (service.state(handle) == AssetState::Loading &&
           std::chrono::steady_clock::now() < deadline) {
        service.update(2.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (service.state(handle) != AssetState::Ready) {
        service.release(handle);
        if (error != nullptr) {
            *error = "animation clip asset did not become ready";
        }
        return false;
    }
    const bool read = service.readAnimationClip(handle, out, error);
    service.release(handle);
    return read;
}

anim::Curve makeAnimationCurve(const hbn::asset::AnimationChannelData& channel,
                               const std::size_t component, const bool looping) {
    anim::Curve curve;
    curve.preWrap = looping ? anim::WrapMode::Loop : anim::WrapMode::ClampForever;
    curve.postWrap = curve.preWrap;
    const std::size_t count = channel.times.size();
    curve.keys.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        anim::Keyframe key;
        key.time = channel.times[index];
        key.value = channel.values[index][component];
        const bool hasNext = index + 1 < count;
        const bool hasPrevious = index > 0;
        if (channel.step) {
            key.constant = hasNext;
        } else if (channel.cubic && channel.inTangents.size() == count &&
                   channel.outTangents.size() == count) {
            key.inSlope = channel.inTangents[index][component];
            key.outSlope = channel.outTangents[index][component];
        } else {
            float outSlope = 0.0F;
            float inSlope = 0.0F;
            if (hasNext && channel.times[index + 1] > key.time) {
                outSlope = (channel.values[index + 1][component] - key.value) /
                           (channel.times[index + 1] - key.time);
            } else if (hasPrevious && channel.times[index] > channel.times[index - 1]) {
                outSlope = (key.value - channel.values[index - 1][component]) /
                           (channel.times[index] - channel.times[index - 1]);
            }
            if (hasPrevious && channel.times[index] > channel.times[index - 1]) {
                inSlope = (key.value - channel.values[index - 1][component]) /
                          (channel.times[index] - channel.times[index - 1]);
            } else {
                inSlope = outSlope;
            }
            key.inSlope = inSlope;
            key.outSlope = outSlope;
        }
        curve.keys.push_back(key);
    }
    return curve;
}

bool convertAnimationClip(const hbn::asset::AnimationClipData& source,
                          const std::vector<hbn::PersistentId>& joints,
                          std::unique_ptr<hbn::animation::AnimationClip>& out, std::string* error) {
    if (joints.empty()) {
        if (error != nullptr) {
            *error = "skin binding has no joints";
        }
        return false;
    }
    auto clip = std::make_unique<anim::BoneLocalClip>();
    clip->looping = true;
    clip->averageSpeed = 1.0F;
    clip->channels.resize(joints.size());
    for (std::size_t index = 0; index < clip->channels.size(); ++index) {
        clip->channels[index].boneIndex = static_cast<std::int32_t>(index);
    }

    std::unordered_map<std::uint64_t, std::size_t> jointIndices;
    jointIndices.reserve(joints.size());
    for (std::size_t index = 0; index < joints.size(); ++index) {
        jointIndices.emplace(joints[index].value, index);
    }

    float maximumTime = 0.0F;
    for (const hbn::asset::AnimationChannelData& channel : source.channels) {
        if (channel.path == hbn::asset::AnimationChannelPath::Weights || channel.times.empty()) {
            continue;
        }
        const auto target = jointIndices.find(channel.target);
        if (target == jointIndices.end()) {
            continue;
        }
        anim::BoneChannel& bone = clip->channels[target->second];
        if (channel.path == hbn::asset::AnimationChannelPath::Translation) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                bone.position[axis] = makeAnimationCurve(channel, axis, clip->looping);
            }
            bone.hasPosition = 1;
        } else if (channel.path == hbn::asset::AnimationChannelPath::Rotation) {
            for (std::size_t axis = 0; axis < 4; ++axis) {
                bone.rotation[axis] = makeAnimationCurve(channel, axis, clip->looping);
            }
            bone.hasRotation = 1;
        } else if (channel.path == hbn::asset::AnimationChannelPath::Scale) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
                bone.scale[axis] = makeAnimationCurve(channel, axis, clip->looping);
            }
            bone.hasScale = 1;
        }
        maximumTime = std::max(maximumTime, channel.times.back());
    }
    clip->length = source.duration > 0.0F ? source.duration : maximumTime;
    if (!(clip->length > 0.0F)) {
        if (error != nullptr) {
            *error = "animation clip has no duration";
        }
        return false;
    }
    std::string encodeError;
    const std::vector<std::uint8_t> encoded = anim::encodeClip(*clip, &encodeError);
    if (encoded.empty()) {
        if (error != nullptr) {
            *error = encodeError.empty() ? "animation clip encoding failed" : encodeError;
        }
        return false;
    }
    std::vector<std::byte> bytes(encoded.size());
    std::memcpy(bytes.data(), encoded.data(), encoded.size());
    std::string decodeError;
    out = hbn::animation::AnimationClip::decode(bytes, &decodeError);
    if (out == nullptr) {
        if (error != nullptr) {
            *error = decodeError.empty() ? "animation clip decode failed" : decodeError;
        }
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

hbn::asset::AssetGuid derivedAnimationGuid(const hbn::asset::AssetGuid& source,
                                           const std::size_t groupIndex) {
    hbn::asset::AssetGuid result = source;
    std::uint64_t salt = 1469598103934665603ull;
    for (const std::uint8_t byte : source.bytes) {
        salt = (salt ^ static_cast<std::uint64_t>(byte)) * 1099511628211ull;
    }
    salt ^= static_cast<std::uint64_t>(groupIndex + 1) * 0x9e3779b97f4a7c15ull;
    for (std::size_t index = 0; index < sizeof(salt); ++index) {
        result.bytes[result.bytes.size() - 1 - index] ^=
            static_cast<std::uint8_t>((salt >> (index * 8)) & 0xff);
    }
    if (!result.valid()) {
        result.bytes[0] = 1;
    }
    return result;
}

bool installSceneAnimationClips(hbn::World& world, hbn::asset::AssetService& service,
                                hbn::scene::AnimatorSystem& animator, std::string* error) {
    entt::registry& registry = world.registry();
    std::vector<hbn::asset::AssetGuid> sourceClips;
    std::vector<entt::entity> sourcePlayers;
    AnimationPlayer sourceTemplate;
    bool hasSourceTemplate = false;
    for (const entt::entity entity : registry.view<AnimationPlayer>()) {
        const AnimationPlayer& player = registry.get<AnimationPlayer>(entity);
        if (registry.try_get<SkinBinding>(entity) == nullptr) {
            sourcePlayers.push_back(entity);
        }
        if (!hasSourceTemplate) {
            sourceTemplate = player;
            sourceTemplate.clips.clear();
            hasSourceTemplate = true;
        }
        for (const hbn::asset::AssetGuid& clip : player.clips) {
            if (!clip.valid()) {
                continue;
            }
            const std::optional<hbn::asset::AssetInfo> info = service.findByGuid(clip);
            if (!info || info->type != "AnimationClipAsset") {
                continue;
            }
            if (std::find(sourceClips.begin(), sourceClips.end(), clip) == sourceClips.end()) {
                sourceClips.push_back(clip);
            }
        }
    }
    if (sourceClips.empty()) {
        return true;
    }

    struct SkeletonGroup {
        std::vector<hbn::PersistentId> joints;
        std::vector<std::pair<hbn::asset::AssetGuid, hbn::asset::AssetGuid>> converted;
    };
    std::vector<SkeletonGroup> groups;
    std::string firstError;
    bool installed = false;
    for (const entt::entity entity : registry.view<SkinBinding>()) {
        const SkinBinding& binding = registry.get<SkinBinding>(entity);
        if (binding.joints.empty()) {
            continue;
        }
        auto group =
            std::find_if(groups.begin(), groups.end(), [&binding](const SkeletonGroup& candidate) {
                return candidate.joints == binding.joints;
            });
        if (group == groups.end()) {
            groups.push_back(SkeletonGroup{binding.joints, {}});
            group = groups.end() - 1;
        }
        const std::size_t groupIndex =
            static_cast<std::size_t>(std::distance(groups.begin(), group));
        AnimationPlayer* existingPlayer = registry.try_get<AnimationPlayer>(entity);
        AnimationPlayer player = existingPlayer != nullptr
                                     ? *existingPlayer
                                     : (hasSourceTemplate ? sourceTemplate : AnimationPlayer{});
        bool changed = false;
        for (const hbn::asset::AssetGuid& sourceGuid : sourceClips) {
            auto existing = std::find_if(
                group->converted.begin(), group->converted.end(),
                [&sourceGuid](const auto& entry) { return entry.first == sourceGuid; });
            hbn::asset::AssetGuid convertedGuid;
            if (existing != group->converted.end()) {
                convertedGuid = existing->second;
            } else {
                hbn::asset::AnimationClipData data;
                std::string loadError;
                if (!loadAnimationClipData(service, sourceGuid, data, &loadError)) {
                    continue;
                }
                std::unique_ptr<hbn::animation::AnimationClip> clip;
                if (!convertAnimationClip(data, binding.joints, clip, &loadError)) {
                    if (firstError.empty()) {
                        firstError = std::move(loadError);
                    }
                    continue;
                }
                convertedGuid = derivedAnimationGuid(sourceGuid, groupIndex);
                if (!animator.setClip(convertedGuid, std::move(clip), &loadError)) {
                    if (firstError.empty()) {
                        firstError = std::move(loadError);
                    }
                    continue;
                }
                group->converted.emplace_back(sourceGuid, convertedGuid);
            }
            auto replaced = std::find(player.clips.begin(), player.clips.end(), sourceGuid);
            if (replaced != player.clips.end()) {
                if (*replaced != convertedGuid) {
                    *replaced = convertedGuid;
                    changed = true;
                }
            } else if (std::find(player.clips.begin(), player.clips.end(), convertedGuid) ==
                       player.clips.end()) {
                player.clips.push_back(convertedGuid);
                changed = true;
            }
        }
        if (!changed) {
            continue;
        }
        if (existingPlayer == nullptr) {
            player.clipIndex = 0;
            player.time = 0.0F;
            player.playing = true;
        }
        world.commands().addComponent<AnimationPlayer>(entity, std::move(player));
        installed = true;
    }

    if (installed) {
        for (const entt::entity entity : sourcePlayers) {
            world.commands().removeComponent<AnimationPlayer>(entity);
        }
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    if (error != nullptr) {
        *error = firstError.empty() ? "no scene animation clips could be installed" : firstError;
    }
    return false;
}
#endif

} // namespace

struct AssetScene::VfxRuntime {
    hbn::World world;
    hbn::vfx::VfxSystem system;
    hbn::scene::CameraPipeline cameraPipeline;
    hbn::scene::SceneResolveSystem sceneResolve;
    hbn::scene::SpriteResolveSystem spriteResolve;
    hbn::scene::PlanarLightResolveSystem planarLightResolve;
    hbn::scene::AnimatorSystem animator;
    std::unique_ptr<hbn::render::EcsBridge> bridge;
    std::unique_ptr<hbn::render::RenderSubmitSystem> submit;
    std::size_t spriteBase = 0;
    bool sceneDriven = false;
};

AssetScene::AssetScene() = default;

AssetScene::~AssetScene() { shutdown(); }

bool AssetScene::initialize(const std::string& root, const std::string& package, std::string* error,
                            const bool requireSampleAssets) {
    shutdown();
    const auto failWith = [&](std::string message) {
        if (error != nullptr) {
            *error = message;
        }
        return fail(std::move(message));
    };
    if (root.empty() || package.empty()) {
        return failWith("asset root and package name are required");
    }

    AssetConfig config;
    config.root = root;
    config.packageName = package;
    config.workerThreads = 1;
    config.frameBudgetMs = 2.0;
    std::string localError;
    if (!service_.initialize(config, &localError)) {
        if (error != nullptr) {
            *error = std::move(localError);
        }
        return false;
    }

    for (const AssetInfo& info : service_.assets()) {
        AssetKind kind = AssetKind::Raw;
        if (info.type == "MaterialAsset") {
            kind = AssetKind::Material;
            ++materialAssetCount_;
        } else if (info.type == "MeshAsset") {
            kind = AssetKind::Mesh;
            ++meshAssetCount_;
        } else {
            continue;
        }
        const AssetHandle handle = service_.load(info.address, kind);
        if (!handle.valid()) {
            service_.shutdown();
            return failWith("failed to queue sample asset: " + info.address);
        }
        loaded_.push_back(LoadedAsset{handle, kind, false});
    }

    if (requireSampleAssets && (materialAssetCount_ == 0 || meshAssetCount_ == 0)) {
        service_.shutdown();
        return failWith("sample package must contain materials and meshes");
    }

    root_ = root;
    initialized_ = true;
    healthy_ = true;
    ready_ = false;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void AssetScene::update(double budgetMs) {
    ZoneNamedN(hbnAssetSceneZone, "AssetScene::update", hbn::profile::tracyEnabled());
    if (!initialized_ || !healthy_) {
        return;
    }
    UpdateTimer timer(lastUpdateMs_, maxUpdateMs_);

    service_.update(budgetMs);
    std::string localError;
    if (!renderAssets_.update(&localError)) {
        (void)fail(std::move(localError));
        return;
    }

    bool materialsComplete = true;
    for (LoadedAsset& asset : loaded_) {
        if (asset.kind != AssetKind::Material) {
            continue;
        }
        if (!asset.submitted) {
            const AssetState state = service_.state(asset.handle);
            if (state == AssetState::Failed || state == AssetState::Invalid) {
                (void)fail("sample material failed to load");
                return;
            }
            if (state == AssetState::Ready) {
                if (!renderAssets_.addMaterialAsync(service_, asset.handle, 0, &localError)) {
                    (void)fail(std::move(localError));
                    return;
                }
                asset.submitted = true;
                materialGuids_.push_back(asset.handle.guid);
            }
        }
        materialsComplete = materialsComplete && asset.submitted;
    }

    if (materialsComplete && renderAssets_.pendingCount() == 0) {
        for (LoadedAsset& asset : loaded_) {
            if (asset.kind != AssetKind::Mesh || asset.submitted) {
                continue;
            }
            const AssetState state = service_.state(asset.handle);
            if (state == AssetState::Failed || state == AssetState::Invalid) {
                (void)fail("sample mesh failed to load");
                return;
            }
            if (state != AssetState::Ready) {
                continue;
            }
            if (!renderAssets_.addMesh(service_, asset.handle, materialGuids_, &localError)) {
                (void)fail(std::move(localError));
                return;
            }
            meshGuids_.push_back(asset.handle.guid);
            asset.submitted = true;
        }
    }

    bool meshesComplete = true;
    for (const LoadedAsset& asset : loaded_) {
        if (asset.kind != AssetKind::Mesh) {
            continue;
        }
        meshesComplete = meshesComplete && asset.submitted;
    }
    ready_ = materialsComplete && meshesComplete && renderAssets_.pendingCount() == 0 &&
             renderAssets_.meshCount() > 0 && renderAssets_.materialCount() > 0;
    const bool sceneActive = vfx_ != nullptr && vfx_->sceneDriven;
    if (ready_ && !meshObjectAdded_ && !sceneActive && !meshGuids_.empty()) {
        if (!renderAssets_.addMeshObject(meshGuids_.front(), &localError)) {
            (void)fail(std::move(localError));
            return;
        }
        meshObjectAdded_ = true;
    }
}

bool AssetScene::initializeVfx(const std::string& effectAsset, std::string* error) {
    if (!initialized_ || !ready_) {
        if (error != nullptr) {
            *error = "asset scene must be ready before initializing vfx";
        }
        return false;
    }
    if (effectAsset.empty()) {
        if (error != nullptr) {
            *error = "vfx effect asset path is required";
        }
        return false;
    }

    vfx_ = std::make_unique<VfxRuntime>();
    vfx_->spriteBase = renderAssets_.sceneSpriteCount();
    vfx_->system.setAssetRoot(root_);
    vfx_->sceneDriven = false;
    gpuVfx_ = isGpuVfxAsset(effectAsset);
    hbn::World& vfxWorld = vfx_->world;
    const hbn::PersistentId cameraId =
        vfxWorld.commands().create({}, [&vfxWorld](const entt::entity entity) {
            hbn::Camera camera;
            camera.aspect = 16.0F / 9.0F;
            camera.clearColor = hbn::Vec4{0.02F, 0.02F, 0.08F, 1.0F};
            vfxWorld.registry().emplace<hbn::Camera>(entity, camera);
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{0.0F, 0.0F, 3.0F};
            vfxWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
    hbn::vfx::VfxEmitter emitter;
    emitter.effect.name = effectAsset;
    emitter.assetPath = effectAsset;
    emitter.effect.emissionRate = 0.0F;
    emitter.effect.maxParticles = 1;
    const hbn::PersistentId id =
        vfxWorld.commands().create({}, [&emitter, &vfxWorld](const entt::entity entity) {
            hbn::LocalTransform transform;
            vfxWorld.registry().emplace<hbn::LocalTransform>(entity, transform);
            vfxWorld.registry().emplace<hbn::vfx::VfxEmitter>(entity, emitter);
        });
    vfxWorld.endFrame(0.0F);
    if (!id.valid() || !cameraId.valid()) {
        vfx_.reset();
        if (error != nullptr) {
            *error = "failed to create vfx emitter";
        }
        return false;
    }
    if (isGpuVfxAsset(effectAsset) && renderDevice_ == nullptr) {
        return syncVfxScene(0.0F, error);
    }
    return updateVfx(0.0F, error);
}

bool AssetScene::initializeScene(const std::string& scenePath, std::string* error) {
    if (!initialized_ || !ready_) {
        if (error != nullptr) {
            *error = "asset scene must be ready before initializing scene";
        }
        return false;
    }
    if (scenePath.empty()) {
        if (error != nullptr) {
            *error = "scene path is required";
        }
        return false;
    }

    std::filesystem::path path(scenePath);
    if (path.is_relative()) {
        path = std::filesystem::path(root_) / path;
    }
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        if (error != nullptr) {
            *error = "failed to open scene: " + path.string();
        }
        return false;
    }
    const std::streamoff size = file.tellg();
    if (size <= 0) {
        if (error != nullptr) {
            *error = "scene file is empty: " + path.string();
        }
        return false;
    }
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    file.seekg(0, std::ios::beg);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!file) {
        if (error != nullptr) {
            *error = "failed to read scene: " + path.string();
        }
        return false;
    }

    hbn::scene::SceneData sceneData;
    if (!hbn::scene::SceneLoader::decode(bytes, sceneData, error)) {
        return false;
    }
    return activateScene(sceneData, error);
}

bool AssetScene::initializeSceneAsset(const std::string& address, std::string* error) {
    if (!initialized_ || !ready_) {
        if (error != nullptr) {
            *error = "asset scene must be ready before initializing scene";
        }
        return false;
    }
    if (address.empty()) {
        if (error != nullptr) {
            *error = "scene asset address is required";
        }
        return false;
    }
    const std::optional<AssetInfo> info = service_.find(address);
    if (!info || info->type != "SceneAsset") {
        if (error != nullptr) {
            *error = "scene asset is not in the manifest: " + address;
        }
        return false;
    }
    const AssetHandle handle = service_.load(info->address, AssetKind::Scene);
    if (!handle.valid()) {
        if (error != nullptr) {
            *error = "scene asset could not be loaded: " + address;
        }
        return false;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (service_.state(handle) == AssetState::Loading &&
           std::chrono::steady_clock::now() < deadline) {
        service_.update(2.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (service_.state(handle) != AssetState::Ready) {
        service_.release(handle);
        if (error != nullptr) {
            *error = "scene asset did not become ready: " + address;
        }
        return false;
    }
    hbn::scene::SceneData sceneData;
    const bool loaded = hbn::scene::SceneLoader::load(service_, handle, sceneData, error);
    service_.release(handle);
    if (!loaded) {
        return false;
    }
    return activateScene(sceneData, error);
}

bool AssetScene::activateScene(const hbn::scene::SceneData& sceneData, std::string* error) {
    vfx_ = std::make_unique<VfxRuntime>();
    vfx_->spriteBase = renderAssets_.sceneSpriteCount();
    vfx_->system.setAssetRoot(root_);
    vfx_->sceneDriven = true;
    vfx_->animator.setAssetService(&service_);
    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadStats stats;
    if (!loader.instantiate(sceneData, vfx_->world, error, &stats)) {
        vfx_.reset();
        return false;
    }
#if defined(HBN_GAME_HAS_ANIM_IMPORT)
    std::string animationImportError;
    if (!installSceneAnimationClips(vfx_->world, service_, vfx_->animator, &animationImportError)) {
        HBN_LOG_WARN("game") << "asset scene animation import skipped: " << animationImportError;
    }
#endif
    vfx_->world.endFrame(0.0F);
    renderAssets_.clearSceneObjects();
    meshObjectAdded_ = false;
    animationWarningLogged_ = false;
    animationPoseInitialized_ = false;
    animationPoseBase_ = 0.0F;
    animationPoseDelta_ = 0.0F;
    if (renderDevice_ != nullptr) {
        setRenderDevice(renderDevice_);
    }
    sceneVfxEmitterCount_ = sceneData.vfxEmitters().size();

    bool sceneGpuVfx = false;
    for (const hbn::scene::SceneVfxEmitterRecord& record : sceneData.vfxEmitters()) {
        sceneGpuVfx = sceneGpuVfx || isGpuVfxAsset(record.emitter.assetPath);
    }
    gpuVfx_ = sceneGpuVfx;

    if (vfx_->world.registry().view<hbn::Camera>().empty()) {
        vfx_->world.commands().create({}, [&vfx = vfx_](const entt::entity entity) {
            hbn::Camera camera;
            camera.aspect = 16.0F / 9.0F;
            camera.clearColor = hbn::Vec4{0.02F, 0.02F, 0.08F, 1.0F};
            vfx->world.registry().emplace<hbn::Camera>(entity, camera);
            hbn::LocalTransform transform;
            transform.position = hbn::Vec3{0.0F, 0.0F, 3.0F};
            vfx->world.registry().emplace<hbn::LocalTransform>(entity, transform);
        });
        vfx_->world.endFrame(0.0F);
    }
    if (sceneGpuVfx && renderDevice_ == nullptr) {
        return syncVfxScene(0.0F, error);
    }
    return updateVfx(0.0F, error);
}

bool AssetScene::syncVfxScene(const float deltaSeconds, std::string* error) {
    if (vfx_ == nullptr) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    if (vfx_->sceneDriven) {
        std::string animationError;
        if (!vfx_->animator.update(vfx_->world, deltaSeconds, &animationError) &&
            !animationError.empty() && !animationWarningLogged_) {
            HBN_LOG_WARN("game") << "asset scene animation skipped: " << animationError;
            animationWarningLogged_ = true;
        }
    }
    if (!hbn::render::updateLocalToWorld(vfx_->world.registry(), error)) {
        return false;
    }
    if (vfx_->sceneDriven) {
        float poseSum = 0.0F;
        for (const auto [entity, transform] :
             vfx_->world.registry().view<hbn::LocalTransform>().each()) {
            (void)entity;
            poseSum += transform.position.x + transform.position.y + transform.position.z +
                       transform.rotation.x + transform.rotation.y + transform.rotation.z +
                       transform.rotation.w + transform.scale.x + transform.scale.y +
                       transform.scale.z;
        }
        if (animationPoseInitialized_) {
            animationPoseDelta_ =
                std::max(animationPoseDelta_, std::abs(poseSum - animationPoseBase_));
        } else {
            animationPoseInitialized_ = true;
        }
        animationPoseBase_ = poseSum;
    }
    if (vfx_->sceneDriven) {
        if (!vfx_->sceneResolve.update(vfx_->world, renderAssets_, error)) {
            return false;
        }
        if (!vfx_->spriteResolve.update(vfx_->world, service_, renderAssets_, error)) {
            return false;
        }
        vfx_->spriteBase = renderAssets_.sceneSpriteCount();
        if (!vfx_->planarLightResolve.update(vfx_->world, service_, renderAssets_, error)) {
            return false;
        }
    }
    vfx_->world.endFrame(deltaSeconds);
    if (auto* scene = renderAssets_.scene()) {
        if (!vfx_->cameraPipeline.update(vfx_->world, *scene, deltaSeconds, error)) {
            return false;
        }
        if (vfx_->cameraPipeline.sync().stats().synced == 0) {
            if (error != nullptr) {
                *error = "camera pipeline produced no synced camera";
            }
            return false;
        }
    }
    renderAssets_.truncateSceneSprites(vfx_->spriteBase);
    return true;
}

bool AssetScene::updateVfx(const float deltaSeconds, std::string* error) {
    if (!syncVfxScene(deltaSeconds, error)) {
        return false;
    }
    if (vfx_ == nullptr) {
        return true;
    }
    if (!vfx_->system.update(vfx_->world, renderAssets_, renderDevice_, deltaSeconds, error)) {
        return false;
    }
    if (vfx_->system.activeGpuInstances() > 0U) {
        gpuVfx_ = true;
    }
    return true;
}

void AssetScene::setRenderDevice(render::RenderDevice* device) noexcept {
    if (renderDevice_ != nullptr) {
        renderDevice_->setDrawSource(nullptr);
    }
    renderDevice_ = device;
    if (vfx_ != nullptr) {
        vfx_->submit.reset();
        if (vfx_->bridge != nullptr) {
            vfx_->bridge->shutdown();
            vfx_->bridge.reset();
        }
    }
    if (device == nullptr || vfx_ == nullptr) {
        return;
    }
    hbn::render::EcsBridgeConfig config;
    config.maxEntitiesPerBatch = 64;
    config.allocatorBytes = 1u << 20;
    config.initialInstanceBytes = 16u << 10;
    config.maxInstanceBytes = 1u << 20;
    auto bridge = std::make_unique<hbn::render::EcsBridge>();
    std::string error;
    if (!bridge->initializeWithResources(device->resources(), config, &error)) {
        HBN_LOG_WARN("game") << "asset scene render bridge unavailable: " << error;
        return;
    }
    vfx_->submit = std::make_unique<hbn::render::RenderSubmitSystem>(*device, *bridge);
    vfx_->bridge = std::move(bridge);
}

bool AssetScene::renderFrame(const std::uint16_t width, const std::uint16_t height,
                             const float time, std::string* error) {
    if (renderDevice_ == nullptr || !renderDevice_->initialized()) {
        if (error != nullptr) {
            *error = "render device is not initialized";
        }
        return false;
    }
    if (vfx_ != nullptr && vfx_->submit != nullptr) {
        return vfx_->submit->submit(vfx_->world, *renderAssets_.scene(), width, height, time,
                                    error);
    }
    return renderDevice_->render(*renderAssets_.scene(), width, height, time, error);
}

void AssetScene::shutdownVfx() noexcept {
    if (vfx_ != nullptr) {
        if (renderDevice_ != nullptr) {
            renderDevice_->setDrawSource(nullptr);
        }
        vfx_->planarLightResolve.reset();
        vfx_->spriteResolve.reset();
        vfx_->submit.reset();
        if (vfx_->bridge != nullptr) {
            vfx_->bridge->shutdown();
            vfx_->bridge.reset();
        }
        vfx_->system.reset();
        vfx_.reset();
    }
    sceneVfxEmitterCount_ = 0;
    gpuVfx_ = false;
}

std::uint32_t AssetScene::activeVfxParticles() const noexcept {
    return vfx_ != nullptr ? vfx_->system.activeParticles() : 0U;
}

std::uint32_t AssetScene::activeVfxGpuInstances() const noexcept {
    return vfx_ != nullptr ? vfx_->system.activeGpuInstances() : 0U;
}

bool AssetScene::usesGpuVfx() const noexcept { return gpuVfx_; }

hbg::render::RenderScene* AssetScene::renderScene() noexcept { return renderAssets_.scene(); }

const hbg::render::RenderScene* AssetScene::renderScene() const noexcept {
    return renderAssets_.scene();
}

void AssetScene::shutdown() {
    if (!initialized_) {
        return;
    }
    shutdownVfx();
    renderDevice_ = nullptr;
    releaseAssets();
    renderAssets_.clear();
    service_.shutdown();
    loaded_.clear();
    materialGuids_.clear();
    meshGuids_.clear();
    meshObjectAdded_ = false;
    animationWarningLogged_ = false;
    gpuVfx_ = false;
    materialAssetCount_ = 0;
    meshAssetCount_ = 0;
    sceneVfxEmitterCount_ = 0;
    ready_ = false;
    initialized_ = false;
    healthy_ = true;
    lastUpdateMs_ = 0.0;
    maxUpdateMs_ = 0.0;
    error_.clear();
    root_.clear();
}

bool AssetScene::initialized() const noexcept { return initialized_; }

bool AssetScene::ready() const noexcept { return ready_ && healthy_; }

bool AssetScene::healthy() const noexcept { return healthy_; }

bool AssetScene::leaks() const { return service_.leaks(); }

const std::string& AssetScene::error() const noexcept { return error_; }

AssetService& AssetScene::assets() noexcept { return service_; }

const AssetService& AssetScene::assets() const noexcept { return service_; }

std::size_t AssetScene::meshCount() const noexcept { return renderAssets_.meshCount(); }

std::size_t AssetScene::materialCount() const noexcept { return renderAssets_.materialCount(); }

std::size_t AssetScene::imageCount() const noexcept { return renderAssets_.imageCount(); }

std::size_t AssetScene::renderObjectCount() const noexcept {
    const std::size_t fallback = renderAssets_.sceneObjectCount();
    return fallback +
           (vfx_ != nullptr && vfx_->sceneDriven ? vfx_->sceneResolve.stats().resolved : 0);
}

std::size_t AssetScene::sceneVfxEmitterCount() const noexcept { return sceneVfxEmitterCount_; }

std::size_t AssetScene::pendingCount() const noexcept { return renderAssets_.pendingCount(); }

std::size_t AssetScene::animationSamples() const noexcept {
    return vfx_ != nullptr ? vfx_->animator.stats().sampled : 0;
}

std::size_t AssetScene::animationAnimators() const noexcept {
    return vfx_ != nullptr ? vfx_->animator.stats().animators : 0;
}

std::size_t AssetScene::animationMissingClips() const noexcept {
    return vfx_ != nullptr ? vfx_->animator.stats().missingClips : 0;
}

std::size_t AssetScene::animationPendingClips() const noexcept {
    return vfx_ != nullptr ? vfx_->animator.stats().pendingClips : 0;
}

std::size_t AssetScene::animationFailures() const noexcept {
    return vfx_ != nullptr ? vfx_->animator.stats().failed : 0;
}

float AssetScene::animationPoseDelta() const noexcept { return animationPoseDelta_; }

std::size_t AssetScene::sceneResolvedObjects() const noexcept {
    return vfx_ != nullptr ? vfx_->sceneResolve.stats().resolved : 0;
}

std::uint64_t AssetScene::revision() const noexcept { return renderAssets_.revision(); }

double AssetScene::lastUpdateMs() const noexcept { return lastUpdateMs_; }

double AssetScene::maxUpdateMs() const noexcept { return maxUpdateMs_; }

bool AssetScene::fail(std::string message) {
    healthy_ = false;
    ready_ = false;
    error_ = std::move(message);
    return false;
}

void AssetScene::releaseAssets() noexcept {
    for (const LoadedAsset& asset : loaded_) {
        service_.release(asset.handle);
    }
    loaded_.clear();
}

} // namespace hbn::game
