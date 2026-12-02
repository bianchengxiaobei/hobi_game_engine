#include <hbn/editor/editor_scene_snapshot.hpp>

#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

bool EditorSceneSnapshot::capture(const hbn::World& world, std::vector<std::byte>& bytes,
                                  std::string* error) {
    hbn::scene::SceneData scene;
    if (!hbn::scene::SceneWriter::write(world, {}, scene, error)) {
        return false;
    }
    if (!hbn::scene::SceneWriter::encode(scene, bytes, error)) {
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorSceneSnapshot::restore(std::span<const std::byte> bytes, hbn::World& world,
                                  std::string* error) {
    hbn::scene::SceneData scene;
    if (!hbn::scene::SceneLoader::decode(bytes, scene, error)) {
        return false;
    }

    std::vector<hbn::PersistentId> existing;
    for (const entt::entity entity : world.registry().view<const hbn::PersistentId>()) {
        const hbn::PersistentId id = world.persistentId(entity);
        if (id.valid()) {
            existing.push_back(id);
        }
    }
    for (const hbn::PersistentId id : existing) {
        world.commands().destroy(id);
    }
    world.endFrame(0.0F);

    hbn::scene::SceneLoader loader;
    hbn::scene::SceneLoadStats stats;
    if (!loader.instantiate(scene, world, error, &stats)) {
        return false;
    }

    hbn::PersistentId::Value highestId = 0;
    for (const entt::entity entity : world.registry().view<const hbn::PersistentId>()) {
        highestId = std::max(highestId, world.persistentId(entity).value);
    }
    if (highestId != 0) {
        world.commands().reserveIdsThrough(highestId);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace hbn::editor