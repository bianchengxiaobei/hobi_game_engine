#include <hbn/timeline/prefab_asset_source.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/world/world.hpp>

#include <chrono>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::timeline {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

} // namespace

PrefabAssetSource::PrefabAssetSource(asset::AssetService& assets, std::string location,
                                     const PersistentId root)
    : assets_(assets), location_(std::move(location)), root_(root) {}

PrefabAssetSource::~PrefabAssetSource() {
    if (handle_.valid()) {
        assets_.release(handle_);
        handle_ = {};
    }
}

bool PrefabAssetSource::load(std::string* error) {
    if (loaded_) {
        return true;
    }
    if (location_.empty()) {
        return fail(error, "prefab asset source has an empty location");
    }
    if (!assets_.initialized()) {
        return fail(error, "prefab asset source requires an initialized AssetService");
    }

    handle_ = assets_.load(location_, asset::AssetKind::Scene);
    if (!handle_.valid()) {
        return fail(error, "prefab asset could not be loaded: " + location_);
    }
    for (int attempt = 0; attempt < 5000 && !assets_.ready(handle_); ++attempt) {
        if (assets_.state(handle_) == asset::AssetState::Failed) {
            assets_.release(handle_);
            handle_ = {};
            return fail(error, "prefab asset failed to load: " + location_);
        }
        assets_.update(1.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (!assets_.ready(handle_)) {
        assets_.release(handle_);
        handle_ = {};
        return fail(error, "prefab asset is not ready: " + location_);
    }

    scene::SceneData document;
    if (!scene::SceneLoader::load(assets_, handle_, document, error)) {
        assets_.release(handle_);
        handle_ = {};
        return false;
    }

    const PersistentId root = root_.valid() ? root_ : document.rootEntity();
    if (!root.valid()) {
        assets_.release(handle_);
        handle_ = {};
        return fail(error, "prefab scene has no root entity: " + location_);
    }

    asset::AssetGuid guid{};
    if (const auto info = assets_.find(location_)) {
        guid = info->guid;
    }

    auto prefab = std::make_unique<scene::Prefab>();
    if (!scene::Prefab::create(document, root, guid, *prefab, error)) {
        assets_.release(handle_);
        handle_ = {};
        return false;
    }
    prefab_ = std::move(prefab);
    loaded_ = true;
    return true;
}

PersistentId PrefabAssetSource::instantiate(World& world, const PersistentId parent,
                                            std::string* error) {
    if (!load(error)) {
        return PersistentId::invalid();
    }
    PersistentId root{};
    if (!prefab_->instantiate(world, parent, LocalTransform{}, error, nullptr, &root)) {
        return PersistentId::invalid();
    }
    return root;
}

void PrefabAssetSource::destroy(World& world, const PersistentId root) noexcept {
    if (!root.valid()) {
        return;
    }
    const entt::entity rootEntity = world.lookup(root);
    if (rootEntity == entt::null) {
        return;
    }

    std::vector<entt::entity> entities;
    std::unordered_set<entt::entity> visited;
    std::vector<entt::entity> stack{rootEntity};
    while (!stack.empty()) {
        const entt::entity entity = stack.back();
        stack.pop_back();
        if (!world.registry().valid(entity) || !visited.insert(entity).second) {
            continue;
        }
        entities.push_back(entity);
        if (const Children* children = world.registry().try_get<Children>(entity)) {
            for (const entt::entity child : children->value) {
                stack.push_back(child);
            }
        }
    }

    for (auto iterator = entities.rbegin(); iterator != entities.rend(); ++iterator) {
        const PersistentId id = world.persistentId(*iterator);
        if (id.valid()) {
            world.commands().destroy(id);
        }
    }
}

} // namespace hbn::timeline
