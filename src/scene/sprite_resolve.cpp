#include <hbn/scene/sprite_resolve.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/asset/render_assets.hpp>
#include <hbn/render/world_transform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/sprite_collision.hpp>
#include <hbn/scene/sprite_geometry.hpp>
#include <hbn/scene/sprite_mask.hpp>
#include <hbn/scene/sprite_skin.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <hbn/components/render.hpp>
#include <render/scene/render_scene.h>
#endif

namespace hbn::scene {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

struct GuidHash {
    std::size_t operator()(const asset::AssetGuid& guid) const noexcept {
        std::size_t hash = 1469598103934665603ull;
        for (const std::uint8_t byte : guid.bytes) {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        return hash;
    }
};

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

const Mat4* entityWorldMatrix(const entt::registry& registry, const entt::entity entity) {
#if defined(HBN_HAS_HBG)
    const components::LocalToWorld* transform = registry.try_get<components::LocalToWorld>(entity);
#else
    const WorldTransform* transform = registry.try_get<WorldTransform>(entity);
#endif
    return transform != nullptr ? &transform->value : nullptr;
}

#endif

} // namespace

SpriteLighting resolveSpriteLighting(const asset::SpriteView& view,
                                     const SpriteRenderer& renderer) {
    SpriteLighting lighting;
    lighting.lit = renderer.lit;
    lighting.normalMapStrength = renderer.normalMapStrength;
    for (const asset::SpriteSecondaryTextureView& secondary : view.secondaryTextures) {
        if (secondary.valid && secondary.name == "_NormalMap") {
            lighting.normalImageIndex = static_cast<std::int32_t>(secondary.imageIndex);
            break;
        }
    }
    return lighting;
}

struct SpriteResolveSystem::Impl {
    struct LoadedSprite {
        asset::AssetHandle handle;
        bool submitted = false;
    };

    std::unordered_map<asset::AssetGuid, LoadedSprite, GuidHash> sprites;
    asset::AssetService* service = nullptr;
    SpriteResolveStats stats;
};

SpriteResolveSystem::SpriteResolveSystem() : impl_(std::make_unique<Impl>()) {}

SpriteResolveSystem::~SpriteResolveSystem() { reset(); }

void SpriteResolveSystem::reset() noexcept {
    if (impl_->service != nullptr && impl_->service->initialized()) {
        for (const auto& [guid, loaded] : impl_->sprites) {
            (void)guid;
            if (loaded.handle.valid()) {
                impl_->service->release(loaded.handle);
            }
        }
    }
    impl_->service = nullptr;
    impl_->sprites.clear();
    impl_->stats = {};
}

const SpriteResolveStats& SpriteResolveSystem::stats() const noexcept { return impl_->stats; }

bool SpriteResolveSystem::update(World& world, asset::AssetService& assets,
                                 asset::RenderAssetRegistry& registry, std::string* error) {
#if !(defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP))
    (void)world;
    (void)assets;
    (void)registry;
    return fail(error, "hbg renderer is unavailable");
#else
    if (error != nullptr) {
        error->clear();
    }
    impl_->stats = {};
    impl_->service = &assets;
    hbg::render::RenderScene* scene = registry.scene();
    if (scene == nullptr) {
        return fail(error, "render assets are unavailable");
    }
    scene->sprites.clear();

    entt::registry& registryWorld = world.registry();
    const auto spriteViewFor = [&](const asset::AssetGuid guid) -> const asset::SpriteView* {
        auto& loaded = impl_->sprites[guid];
        if (!loaded.handle.valid()) {
            const std::optional<asset::AssetInfo> info = assets.findByGuid(guid);
            if (!info) {
                ++impl_->stats.skipped;
                return nullptr;
            }
            loaded.handle = assets.load(info->address, asset::AssetKind::Sprite);
            if (!loaded.handle.valid()) {
                ++impl_->stats.skipped;
                return nullptr;
            }
        }
        const asset::AssetState state = assets.state(loaded.handle);
        if (state == asset::AssetState::Failed || state == asset::AssetState::Invalid) {
            ++impl_->stats.skipped;
            return nullptr;
        }
        if (state != asset::AssetState::Ready) {
            ++impl_->stats.pending;
            return nullptr;
        }
        if (!loaded.submitted) {
            std::string localError;
            if (!registry.addSpriteAsync(assets, loaded.handle, 0, &localError)) {
                loaded.submitted = true;
                ++impl_->stats.skipped;
                return nullptr;
            }
            loaded.submitted = true;
        }
        const asset::SpriteView* view = registry.sprite(guid);
        if (view == nullptr || !view->valid || view->textureWidth == 0 ||
            view->textureHeight == 0) {
            ++impl_->stats.pending;
            return nullptr;
        }
        return view;
    };

    const auto resolveSkinQuads = [&](const entt::entity entity, const asset::SpriteView& view,
                                      const SpriteRenderer& renderer, const Mat4& worldMatrix,
                                      const SpriteGeometry& geometry,
                                      std::vector<SpriteSkinQuad>& skinnedQuads,
                                      std::vector<Mat4>* boneWorldOut) {
        skinnedQuads.clear();
        if (boneWorldOut != nullptr) {
            boneWorldOut->clear();
        }
        const SkinBinding* binding = registryWorld.try_get<SkinBinding>(entity);
        if (binding == nullptr || binding->joints.empty() || view.bones.empty() ||
            view.skin.vertices.empty()) {
            return false;
        }
        std::vector<Mat4> bindMatrices;
        if (!buildSpriteBoneBindMatrices(view, worldMatrix, geometry.targetSize, bindMatrices,
                                         nullptr, renderer.flipX, renderer.flipY)) {
            return false;
        }
        std::vector<Mat4> boneWorld(view.bones.size(), Mat4::identity());
        bool matched = false;
        for (std::size_t boneIndex = 0; boneIndex < view.bones.size(); ++boneIndex) {
            boneWorld[boneIndex] = bindMatrices[boneIndex];
            const asset::SpriteBoneView& bone = view.bones[boneIndex];
            entt::entity joint = entt::null;
            for (const PersistentId jointId : binding->joints) {
                const entt::entity candidate = world.lookup(jointId);
                if (candidate == entt::null) {
                    continue;
                }
                const Name* name = registryWorld.try_get<Name>(candidate);
                if (name != nullptr && (name->value == bone.name || name->value == bone.id)) {
                    joint = candidate;
                    break;
                }
            }
            if (joint == entt::null && binding->joints.size() == view.bones.size()) {
                const entt::entity candidate = world.lookup(binding->joints[boneIndex]);
                if (candidate != entt::null) {
                    joint = candidate;
                }
            }
            if (joint != entt::null) {
                if (const Mat4* jointWorld = entityWorldMatrix(registryWorld, joint);
                    jointWorld != nullptr) {
                    boneWorld[boneIndex] = *jointWorld;
                    matched = true;
                }
            }
        }
        if (!matched || !buildSpriteSkinGeometry(view, geometry, worldMatrix, renderer.flipX,
                                                 renderer.flipY, boneWorld, skinnedQuads,
                                                 nullptr)) {
            skinnedQuads.clear();
            return false;
        }
        if (boneWorldOut != nullptr) {
            *boneWorldOut = std::move(boneWorld);
        }
        return true;
    };

    struct ResolvedMask {
        SpriteMaskRange range;
        std::vector<hbg::render::Sprite> sources;
    };
    std::vector<ResolvedMask> masks;
    for (const entt::entity entity : registryWorld.view<SpriteMask>()) {
        const SpriteMask& mask = registryWorld.get<SpriteMask>(entity);
        if (!mask.enabled) {
            continue;
        }
        const SpriteRenderer* renderer = registryWorld.try_get<SpriteRenderer>(entity);
        const asset::AssetGuid guid =
            mask.sprite.valid()
                ? mask.sprite
                : (renderer != nullptr ? renderer->sprite : asset::AssetGuid{});
        if (!guid.valid()) {
            continue;
        }
        const Mat4* worldMatrix = entityWorldMatrix(registryWorld, entity);
        if (worldMatrix == nullptr) {
            ++impl_->stats.skipped;
            continue;
        }
        const asset::SpriteView* view = spriteViewFor(guid);
        if (view == nullptr) {
            continue;
        }
        SpriteRenderer sourceRenderer;
        if (renderer != nullptr) {
            sourceRenderer = *renderer;
        }
        sourceRenderer.sprite = guid;
        const SpriteGeometry geometry = buildSpriteGeometry(*view, sourceRenderer);
        if (geometry.quads.empty()) {
            continue;
        }
        std::vector<SpriteSkinQuad> skinnedQuads;
        resolveSkinQuads(entity, *view, sourceRenderer, *worldMatrix, geometry, skinnedQuads,
                         nullptr);
        std::vector<SpriteMaskSourceQuad> sourceQuads;
        std::string sourceError;
        if (!buildSpriteMaskSourceQuads(geometry, *worldMatrix, skinnedQuads, sourceQuads,
                                        &sourceError)) {
            ++impl_->stats.skipped;
            continue;
        }
        ResolvedMask resolved;
        resolved.range.sortingLayer = sourceRenderer.sortingLayer;
        resolved.range.sortingOrder = sourceRenderer.sortingOrder;
        resolved.range.frontRange = mask.frontRange;
        resolved.range.backRange = mask.backRange;
        resolved.range.enabled = mask.enabled;
        for (const SpriteMaskSourceQuad& quad : sourceQuads) {
            hbg::render::Sprite source;
            source.imageIndex = static_cast<int>(view->imageIndex);
            source.uvRect = hbg::Vec4{quad.uvRect.x, quad.uvRect.y, quad.uvRect.z, quad.uvRect.w};
            source.size = hbg::Vec2{quad.rect.z, quad.rect.w};
            source.pivot = hbg::Vec2{-quad.rect.x / quad.rect.z, -quad.rect.y / quad.rect.w};
            source.color = hbg::Vec4{1.0f, 1.0f, 1.0f, 1.0f};
            source.world = hbg::Mat4{};
            std::copy(worldMatrix->values.begin(), worldMatrix->values.end(),
                      source.world.values.begin());
            source.alphaClip = true;
            source.alphaCutoff = mask.alphaCutoff;
            source.maskSource = true;
            source.maskCutoff = mask.alphaCutoff;
            source.lit = false;
            if (quad.skinned) {
                source.customGeometry = true;
                source.vertices = quad.vertices;
            }
            source.worldBounds.min = quad.boundsMin;
            source.worldBounds.max = quad.boundsMax;
            resolved.sources.push_back(source);
        }
        if (!resolved.sources.empty()) {
            masks.push_back(std::move(resolved));
        }
    }
    std::stable_sort(
        masks.begin(), masks.end(), [](const ResolvedMask& lhs, const ResolvedMask& rhs) {
            if (lhs.range.sortingLayer != rhs.range.sortingLayer) {
                return lhs.range.sortingLayer < rhs.range.sortingLayer;
            }
            return lhs.range.sortingOrder < rhs.range.sortingOrder;
        });
    if (masks.size() > kMaxSpriteMaskDepth) {
        masks.resize(kMaxSpriteMaskDepth);
    }
    std::vector<SpriteMaskRange> maskRanges;
    maskRanges.reserve(masks.size());
    for (ResolvedMask& mask : masks) {
        maskRanges.push_back(mask.range);
        for (hbg::render::Sprite& source : mask.sources) {
            scene->sprites.push_back(std::move(source));
        }
        ++impl_->stats.masks;
    }

    for (const entt::entity entity : registryWorld.view<SpriteRenderer>()) {
        ++impl_->stats.renderers;
        const SpriteRenderer& renderer = registryWorld.get<SpriteRenderer>(entity);
        if (registryWorld.try_get<SpriteMask>(entity) != nullptr || !renderer.sprite.valid()) {
            continue;
        }
        const Mat4* worldMatrix = entityWorldMatrix(registryWorld, entity);
        if (worldMatrix == nullptr) {
            ++impl_->stats.skipped;
            continue;
        }

        const asset::SpriteView* view = spriteViewFor(renderer.sprite);
        if (view == nullptr) {
            continue;
        }
        hbg::render::SpriteMaskMode maskMode = hbg::render::SpriteMaskMode::None;
        std::uint8_t maskDepth = 0;
        if (renderer.maskInteraction != SpriteMaskInteraction::None) {
            maskDepth = spriteMaskDepthFor(maskRanges, renderer.sortingLayer, renderer.sortingOrder);
            if (maskDepth > 0) {
                maskMode = renderer.maskInteraction == SpriteMaskInteraction::VisibleInside
                               ? hbg::render::SpriteMaskMode::VisibleInside
                               : hbg::render::SpriteMaskMode::VisibleOutside;
            }
        }

        const Collider* collider = registryWorld.try_get<Collider>(entity);
        const Collider2D* collider2D = registryWorld.try_get<Collider2D>(entity);
        const RigidBody2D* body2D = registryWorld.try_get<RigidBody2D>(entity);
        const bool wantsSpritePhysics2D =
            collider2D != nullptr ? collider2D->shape == Collider2DShape::Sprite
                                  : (body2D != nullptr && collider == nullptr);
        const MeshCollision* existingCollision = registryWorld.try_get<MeshCollision>(entity);
        const bool canBakeCollision =
            (wantsSpritePhysics2D ||
             (collider != nullptr && collider->shape == ColliderShape::Mesh)) &&
            registryWorld.try_get<MeshRenderer>(entity) == nullptr &&
            registryWorld.try_get<CompoundCollider>(entity) == nullptr;
        const SpriteGeometry geometry = buildSpriteGeometry(*view, renderer);
        std::vector<SpriteSkinQuad> skinnedQuads;
        std::vector<Mat4> skinBoneWorld;
        const bool skinActive =
            !geometry.quads.empty() &&
            resolveSkinQuads(entity, *view, renderer, *worldMatrix, geometry, skinnedQuads,
                             &skinBoneWorld);
        if (canBakeCollision) {
            MeshCollision collision;
            if (buildSpriteCollisionMesh(*view, renderer, registry.revision(), collision,
                                         nullptr)) {
                if (skinActive && !skinBoneWorld.empty()) {
                    MeshCollision skinnedCollision;
                    if (buildSpriteSkinnedCollisionMesh(
                            *view, geometry, *worldMatrix, renderer.flipX, renderer.flipY,
                            skinBoneWorld, collision, skinnedCollision, nullptr)) {
                        collision = std::move(skinnedCollision);
                    }
                }
                const bool changed = existingCollision == nullptr ||
                                     existingCollision->mesh != collision.mesh ||
                                     existingCollision->revision != collision.revision ||
                                     existingCollision->settings != collision.settings ||
                                     existingCollision->vertices != collision.vertices ||
                                     existingCollision->indices != collision.indices;
                if (changed) {
                    world.commands().addComponent<MeshCollision>(entity, std::move(collision));
                }
                ++impl_->stats.colliders;
            } else if (existingCollision != nullptr && existingCollision->mesh == renderer.sprite) {
                world.commands().removeComponent<MeshCollision>(entity);
            }
        } else if (existingCollision != nullptr && existingCollision->mesh == renderer.sprite) {
            world.commands().removeComponent<MeshCollision>(entity);
        }
        if (geometry.quads.empty()) {
            ++impl_->stats.skipped;
            continue;
        }
        const SpriteLighting lighting = resolveSpriteLighting(*view, renderer);
        const hbg::Vec3 sortPosition = hbg::transformPoint(
            *worldMatrix, hbg::Vec3{geometry.sortOffset.x, geometry.sortOffset.y, 0.0f});
        for (std::size_t quadIndex = 0; quadIndex < geometry.quads.size(); ++quadIndex) {
            const SpriteGeometryQuad& quad = geometry.quads[quadIndex];
            if (quad.rect.z <= 0.0f || quad.rect.w <= 0.0f) {
                continue;
            }
            hbg::render::Sprite sprite;
            sprite.imageIndex = static_cast<int>(view->imageIndex);
            sprite.uvRect = hbg::Vec4{quad.uvRect.x, quad.uvRect.y, quad.uvRect.z, quad.uvRect.w};
            sprite.size = hbg::Vec2{quad.rect.z, quad.rect.w};
            sprite.pivot = hbg::Vec2{-quad.rect.x / quad.rect.z, -quad.rect.y / quad.rect.w};
            sprite.color =
                hbg::Vec4{renderer.color.x, renderer.color.y, renderer.color.z, renderer.color.w};
            sprite.world = hbg::Mat4{};
            std::copy(worldMatrix->values.begin(), worldMatrix->values.end(),
                      sprite.world.values.begin());
            sprite.sortingLayer = renderer.sortingLayer;
            sprite.sortingOrder = renderer.sortingOrder;
            sprite.rendererPriority = renderer.rendererPriority;
            sprite.alphaClip = renderer.alphaClip;
            sprite.alphaCutoff = renderer.alphaCutoff;
            sprite.maskMode = maskMode;
            sprite.maskDepth = maskDepth;
            sprite.lit = lighting.lit;
            sprite.lightLayerMask = renderer.lightLayerMask;
            sprite.normalImageIndex = lighting.normalImageIndex;
            sprite.normalMapStrength = lighting.normalMapStrength;
            for (const asset::SpriteSecondaryTextureView& secondary : view->secondaryTextures) {
                if (!secondary.valid || secondary.slot >= sprite.secondaryImageIndices.size()) {
                    continue;
                }
                sprite.secondaryImageIndices[secondary.slot] =
                    static_cast<std::int32_t>(secondary.imageIndex);
                sprite.secondaryMask |= std::uint32_t{1} << secondary.slot;
            }
            sprite.customSortPosition = true;
            sprite.sortPosition = sortPosition;
            if (skinActive && quadIndex < skinnedQuads.size()) {
                sprite.customGeometry = true;
                sprite.vertices = skinnedQuads[quadIndex];
            }

            const float x0 = quad.rect.x;
            const float x1 = quad.rect.x + quad.rect.z;
            const float y0 = quad.rect.y;
            const float y1 = quad.rect.y + quad.rect.w;
            Vec3 minimum{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                         std::numeric_limits<float>::max()};
            Vec3 maximum{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
                         -std::numeric_limits<float>::max()};
            const Vec3 corners[4] = {
                hbg::transformPoint(sprite.world, hbg::Vec3{x0, y0, 0.0f}),
                hbg::transformPoint(sprite.world, hbg::Vec3{x1, y0, 0.0f}),
                hbg::transformPoint(sprite.world, hbg::Vec3{x1, y1, 0.0f}),
                hbg::transformPoint(sprite.world, hbg::Vec3{x0, y1, 0.0f}),
            };
            const Vec3* boundsCorners = skinActive ? sprite.vertices.data() : corners;
            for (int cornerIndex = 0; cornerIndex < 4; ++cornerIndex) {
                const Vec3& corner = boundsCorners[cornerIndex];
                minimum.x = std::min(minimum.x, corner.x);
                minimum.y = std::min(minimum.y, corner.y);
                minimum.z = std::min(minimum.z, corner.z);
                maximum.x = std::max(maximum.x, corner.x);
                maximum.y = std::max(maximum.y, corner.y);
                maximum.z = std::max(maximum.z, corner.z);
            }
            sprite.worldBounds.min = minimum;
            sprite.worldBounds.max = maximum;
            scene->sprites.push_back(sprite);
        }
        ++impl_->stats.resolved;
    }
    scene->recomputeBounds();
    return true;
#endif
}

} // namespace hbn::scene
