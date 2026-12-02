#include <hbn/editor/editor_asset_drop.hpp>

#include <hbn/vfx/vfx.hpp>
#include <hbn/vfx/vfx_asset.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/scene/prefab.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/world/world.hpp>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <utility>
#include <vector>

namespace hbn::editor {

EditorAssetDrop::EditorAssetDrop(hbn::World& world) : world_(&world) {}

void EditorAssetDrop::setWorld(hbn::World& world) { world_ = &world; }

hbn::PersistentId EditorAssetDrop::addMesh(const EditorAssetView& asset, hbn::PersistentId parent,
                                           std::string* error) {
    return addMeshAt(asset, parent, {}, error);
}

hbn::PersistentId EditorAssetDrop::addMeshAt(const EditorAssetView& asset, hbn::PersistentId parent,
                                             const hbn::Vec3& position, std::string* error) {
    if (world_ == nullptr) {
        if (error != nullptr) {
            *error = "asset drop requires a world";
        }
        return hbn::PersistentId::invalid();
    }
    if (asset.type != "MeshAsset") {
        if (error != nullptr) {
            *error = "only MeshAsset can be added to the scene";
        }
        return hbn::PersistentId::invalid();
    }
    if (!asset.guid.valid()) {
        if (error != nullptr) {
            *error = "mesh asset has no valid guid";
        }
        return hbn::PersistentId::invalid();
    }
    if (parent.valid() && world_->lookup(parent) == entt::null) {
        if (error != nullptr) {
            *error = "asset parent does not exist";
        }
        return hbn::PersistentId::invalid();
    }

    hbn::World& world = *world_;
    const std::string name = asset.address.empty() ? "MeshAsset" : asset.address;
    const hbn::PersistentId id = world.commands().create(
        parent, [&world, &name, &asset, &position, parent](const entt::entity entity) {
            hbn::Name entityName;
            entityName.value = name;
            world.registry().emplace<hbn::Name>(entity, std::move(entityName));
            hbn::LocalTransform transform;
            transform.position = position;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::MeshRenderer renderer;
            renderer.mesh = asset.guid;
            world.registry().emplace<hbn::MeshRenderer>(entity, std::move(renderer));
            if (parent.valid()) {
                auto& children =
                    world.registry().get_or_emplace<hbn::Children>(world.lookup(parent));
                children.value.push_back(entity);
            }
        });
    world.endFrame(0.0F);
    if (!id.valid()) {
        if (error != nullptr) {
            *error = "failed to create asset entity";
        }
        return hbn::PersistentId::invalid();
    }
    if (error != nullptr) {
        error->clear();
    }
    return id;
}

hbn::PersistentId EditorAssetDrop::addSprite(const EditorAssetView& asset, hbn::PersistentId parent,
                                             std::string* error) {
    return addSpriteAt(asset, parent, {}, error);
}

hbn::PersistentId EditorAssetDrop::addSpriteAt(const EditorAssetView& asset,
                                               hbn::PersistentId parent, const hbn::Vec3& position,
                                               std::string* error) {
    if (world_ == nullptr) {
        if (error != nullptr) {
            *error = "asset drop requires a world";
        }
        return hbn::PersistentId::invalid();
    }
    if (asset.type != "SpriteAsset") {
        if (error != nullptr) {
            *error = "only SpriteAsset can be added as a sprite";
        }
        return hbn::PersistentId::invalid();
    }
    if (!asset.guid.valid()) {
        if (error != nullptr) {
            *error = "sprite asset has no valid guid";
        }
        return hbn::PersistentId::invalid();
    }
    if (parent.valid() && world_->lookup(parent) == entt::null) {
        if (error != nullptr) {
            *error = "asset parent does not exist";
        }
        return hbn::PersistentId::invalid();
    }

    hbn::World& world = *world_;
    const std::string name = asset.address.empty() ? "SpriteAsset" : asset.address;
    const hbn::PersistentId id = world.commands().create(
        parent, [&world, &name, &asset, &position, parent](const entt::entity entity) {
            hbn::Name entityName;
            entityName.value = name;
            world.registry().emplace<hbn::Name>(entity, std::move(entityName));
            hbn::LocalTransform transform;
            transform.position = position;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::SpriteRenderer renderer;
            renderer.sprite = asset.guid;
            world.registry().emplace<hbn::SpriteRenderer>(entity, std::move(renderer));
            if (parent.valid()) {
                auto& children =
                    world.registry().get_or_emplace<hbn::Children>(world.lookup(parent));
                children.value.push_back(entity);
            }
        });
    world.endFrame(0.0F);
    if (!id.valid()) {
        if (error != nullptr) {
            *error = "failed to create sprite entity";
        }
        return hbn::PersistentId::invalid();
    }
    if (error != nullptr) {
        error->clear();
    }
    return id;
}

hbn::PersistentId EditorAssetDrop::addVfx(const EditorAssetView& asset, hbn::PersistentId parent,
                                          std::string* error) {
    return addVfxAt(asset, parent, {}, error);
}

hbn::PersistentId EditorAssetDrop::addVfxAt(const EditorAssetView& asset, hbn::PersistentId parent,
                                            const hbn::Vec3& position, std::string* error) {
    if (world_ == nullptr) {
        if (error != nullptr) {
            *error = "asset drop requires a world";
        }
        return hbn::PersistentId::invalid();
    }
    if (asset.type != "VfxEffectAsset") {
        if (error != nullptr) {
            *error = "only VfxEffectAsset can be added as a VfxEmitter";
        }
        return hbn::PersistentId::invalid();
    }
    if (asset.address.empty()) {
        if (error != nullptr) {
            *error = "vfx effect asset has no address";
        }
        return hbn::PersistentId::invalid();
    }
    if (parent.valid() && world_->lookup(parent) == entt::null) {
        if (error != nullptr) {
            *error = "asset parent does not exist";
        }
        return hbn::PersistentId::invalid();
    }

    hbn::World& world = *world_;
    const std::string name = "VfxEffect";
    const hbn::PersistentId id = world.commands().create(
        parent, [&world, &name, &asset, &position, parent](const entt::entity entity) {
            hbn::Name entityName;
            entityName.value = name;
            world.registry().emplace<hbn::Name>(entity, std::move(entityName));
            hbn::LocalTransform transform;
            transform.position = position;
            world.registry().emplace<hbn::LocalTransform>(entity, transform);
            hbn::vfx::VfxEmitter emitter;
            emitter.effect.name = asset.address;
            emitter.assetPath = asset.address;
            world.registry().emplace<hbn::vfx::VfxEmitter>(entity, std::move(emitter));
            if (parent.valid()) {
                auto& children =
                    world.registry().get_or_emplace<hbn::Children>(world.lookup(parent));
                children.value.push_back(entity);
            }
        });
    world.endFrame(0.0F);
    if (!id.valid()) {
        if (error != nullptr) {
            *error = "failed to create vfx entity";
        }
        return hbn::PersistentId::invalid();
    }
    if (error != nullptr) {
        error->clear();
    }
    return id;
}

bool EditorAssetDrop::saveVfxAsset(const hbn::PersistentId entity, const std::string& assetRoot,
                                   std::string* relativePath, std::string* error) {
#if !defined(HBN_EDITOR_HAS_VFX)
    (void)entity;
    (void)assetRoot;
    (void)relativePath;
    if (error != nullptr) {
        *error = "vfx module is disabled";
    }
    return false;
#else
    if (world_ == nullptr) {
        if (error != nullptr) {
            *error = "asset drop requires a world";
        }
        return false;
    }
    if (assetRoot.empty()) {
        if (error != nullptr) {
            *error = "vfx asset save requires an asset root";
        }
        return false;
    }
    const entt::entity resolved = world_->lookup(entity);
    if (resolved == entt::null) {
        if (error != nullptr) {
            *error = "selected entity does not exist";
        }
        return false;
    }
    hbn::vfx::VfxEmitter* emitter = world_->registry().try_get<hbn::vfx::VfxEmitter>(resolved);
    if (emitter == nullptr) {
        if (error != nullptr) {
            *error = "selected entity has no VfxEmitter";
        }
        return false;
    }

    std::string stem = emitter->effect.name;
    if (stem.empty()) {
        stem = "effect";
    }
    for (char& character : stem) {
        const auto byte = static_cast<unsigned char>(character);
        if (!std::isalnum(byte) && character != '_' && character != '-') {
            character = '_';
        }
    }
    if (stem.empty()) {
        stem = "effect";
    }
    const std::filesystem::path root(assetRoot);
    std::error_code fsError;
    std::filesystem::create_directories(root / "effects", fsError);
    if (fsError) {
        if (error != nullptr) {
            *error = "failed to create vfx asset directory: " + fsError.message();
        }
        return false;
    }
    const std::string relative = "effects/" + stem + ".vfx.json";

    hbn::vfx::VfxEffectAssetMetadata metadata;
    const auto endsWith = [](const std::string& value, const std::string_view suffix) {
        return value.size() >= suffix.size() &&
               value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    if (endsWith(emitter->assetPath, ".vfxb")) {
        metadata.gpuAssetPath = emitter->assetPath;
    } else if (endsWith(emitter->assetPath, ".vfx.json")) {
        hbn::vfx::VfxSystem resolver;
        resolver.setAssetRoot(assetRoot);
        hbn::vfx::VfxEffectDesc previousEffect;
        (void)hbn::vfx::loadVfxEffectAssetFile(resolver.resolveAssetPath(emitter->assetPath),
                                               previousEffect, metadata, nullptr);
    }

    std::string saveError;
    if (!hbn::vfx::saveVfxEffectAssetFile((root / relative).string(), emitter->effect, metadata,
                                          true, &saveError)) {
        if (error != nullptr) {
            *error = std::move(saveError);
        }
        return false;
    }
    emitter->assetPath = relative;
    if (relativePath != nullptr) {
        *relativePath = relative;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

bool EditorAssetDrop::assignVfxAsset(const hbn::PersistentId entity, const std::string& assetRoot,
                                     const std::string& sourcePath, std::string* error) {
#if !defined(HBN_EDITOR_HAS_VFX)
    (void)entity;
    (void)assetRoot;
    (void)sourcePath;
    if (error != nullptr) {
        *error = "vfx module is disabled";
    }
    return false;
#else
    if (world_ == nullptr) {
        if (error != nullptr) {
            *error = "asset drop requires a world";
        }
        return false;
    }
    if (sourcePath.empty()) {
        if (error != nullptr) {
            *error = "vfx asset path is empty";
        }
        return false;
    }
    const entt::entity resolved = world_->lookup(entity);
    if (resolved == entt::null) {
        if (error != nullptr) {
            *error = "selected entity does not exist";
        }
        return false;
    }
    if (world_->registry().try_get<hbn::vfx::VfxEmitter>(resolved) == nullptr) {
        if (error != nullptr) {
            *error = "selected entity has no VfxEmitter";
        }
        return false;
    }

    std::error_code pathError;
    std::filesystem::path source = std::filesystem::absolute(sourcePath, pathError);
    if (pathError) {
        source = std::filesystem::path(sourcePath);
        pathError.clear();
    }
    if (!std::filesystem::is_regular_file(source, pathError) || pathError) {
        if (error != nullptr) {
            *error = "vfx asset file does not exist: " + source.string();
        }
        return false;
    }

    hbn::vfx::VfxEffectDesc effect;
    hbn::vfx::VfxEffectAssetMetadata metadata;
    std::string loadError;
    if (!hbn::vfx::loadVfxEffectAssetFile(source.string(), effect, metadata, &loadError)) {
        if (error != nullptr) {
            *error = std::move(loadError);
        }
        return false;
    }

    std::filesystem::path stored = source;
    if (!assetRoot.empty()) {
        const std::filesystem::path relative =
            std::filesystem::relative(source, std::filesystem::path(assetRoot), pathError);
        if (!pathError && !relative.empty() && relative.begin() != relative.end() &&
            *relative.begin() != std::filesystem::path("..")) {
            stored = relative;
        }
    }
    const std::string storedPath = stored.generic_string();
    world_->commands().withComponent(resolved, [&](const entt::entity target) {
        if (auto* emitter = world_->registry().try_get<hbn::vfx::VfxEmitter>(target);
            emitter != nullptr) {
            emitter->effect = effect;
            emitter->assetPath = storedPath;
        }
    });
    world_->endFrame(0.0F);
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

hbn::PersistentId EditorAssetDrop::addPrefab(const EditorAssetView& asset,
                                             const hbn::PersistentId parent, std::string* error) {
    return addPrefabAt(asset, parent, {}, error);
}

hbn::PersistentId EditorAssetDrop::addPrefabAt(const EditorAssetView& asset,
                                               const hbn::PersistentId parent,
                                               const hbn::Vec3& position, std::string* error) {
    if (world_ == nullptr) {
        if (error != nullptr) {
            *error = "asset drop requires a world";
        }
        return hbn::PersistentId::invalid();
    }
    if (asset.type != "PrefabAsset") {
        if (error != nullptr) {
            *error = "only PrefabAsset can be added as a prefab";
        }
        return hbn::PersistentId::invalid();
    }
    if (asset.path.empty()) {
        if (error != nullptr) {
            *error = "prefab asset has no file path";
        }
        return hbn::PersistentId::invalid();
    }
    std::ifstream input(asset.path, std::ios::binary);
    if (!input) {
        if (error != nullptr) {
            *error = "could not read prefab file: " + asset.path;
        }
        return hbn::PersistentId::invalid();
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }

    hbn::scene::Prefab prefab;
    if (!hbn::scene::Prefab::decode(std::span<const std::byte>(bytes), prefab, error)) {
        return hbn::PersistentId::invalid();
    }
    if (parent.valid() && world_->lookup(parent) == entt::null) {
        if (error != nullptr) {
            *error = "prefab parent does not exist";
        }
        return hbn::PersistentId::invalid();
    }

    hbn::LocalTransform transform;
    transform.position = position;
    hbn::PersistentId root;
    if (!prefab.instantiateDeferred(*world_, world_->commands(), parent, transform, error, nullptr,
                                    &root)) {
        return hbn::PersistentId::invalid();
    }
    world_->endFrame(0.0F);
    if (!root.valid()) {
        if (error != nullptr) {
            *error = "prefab did not create a root entity";
        }
        return hbn::PersistentId::invalid();
    }
    if (error != nullptr) {
        error->clear();
    }
    return root;
}

} // namespace hbn::editor
