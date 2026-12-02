#include <hbn/editor/editor_prefab_panel.hpp>

#include <hbn/editor/editor_asset_browser.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/world/world.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::editor {

bool EditorPrefabPanel::createFromSelection(const hbn::World& world, const hbn::PersistentId root,
                                            std::string* error) {
    if (editing_) {
        if (error != nullptr) {
            *error = "exit prefab edit before creating a prefab";
        }
        return false;
    }
    if (!root.valid() || world.lookup(root) == entt::null) {
        if (error != nullptr) {
            *error = "select an entity to create a prefab";
        }
        return false;
    }
    hbn::scene::SceneData scene;
    if (!hbn::scene::SceneWriter::write(world, {}, scene, error)) {
        return false;
    }
    if (!hbn::scene::Prefab::create(scene, root, {}, prefab_, error)) {
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorPrefabPanel::instantiate(hbn::World& world, const hbn::PersistentId parent,
                                    const hbn::LocalTransform& rootTransform, std::string* error,
                                    hbn::PersistentId* outRoot) {
    if (!prefab_.valid()) {
        if (error != nullptr) {
            *error = "create a prefab first";
        }
        return false;
    }
    hbn::scene::PrefabInstanceStats stats;
    hbn::PersistentId root;
    if (!prefab_.instantiateDeferred(world, world.commands(), parent, rootTransform, error, &stats,
                                     &root)) {
        return false;
    }
    world.endFrame(0.0F);
    if (!root.valid()) {
        if (error != nullptr) {
            *error = "prefab did not create a root entity";
        }
        return false;
    }
    if (outRoot != nullptr) {
        *outRoot = root;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorPrefabPanel::save(const std::string_view path, std::string* error) const {
    if (!prefab_.valid()) {
        if (error != nullptr) {
            *error = "create a prefab first";
        }
        return false;
    }
    std::vector<std::byte> bytes;
    if (!prefab_.encode(bytes, error)) {
        return false;
    }
    const std::filesystem::path target(path);
    const std::filesystem::path temporary = target.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            if (error != nullptr) {
                *error = "could not write prefab file: " + target.string();
            }
            return false;
        }
        output.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        if (!output) {
            if (error != nullptr) {
                *error = "failed to write prefab file";
            }
            return false;
        }
    }
    std::error_code fsError;
    std::filesystem::remove(target, fsError);
    fsError.clear();
    std::filesystem::rename(temporary, target, fsError);
    if (fsError) {
        if (error != nullptr) {
            *error = "failed to finalize prefab file: " + fsError.message();
        }
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorPrefabPanel::load(const std::string_view path, std::string* error) {
    if (editing_) {
        if (error != nullptr) {
            *error = "exit prefab edit before loading a prefab";
        }
        return false;
    }
    std::ifstream input(std::string(path), std::ios::binary);
    if (!input) {
        if (error != nullptr) {
            *error = "could not read prefab file: " + std::string(path);
        }
        return false;
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }
    hbn::scene::Prefab loaded;
    if (!hbn::scene::Prefab::decode(std::span<const std::byte>(bytes), loaded, error)) {
        return false;
    }
    prefab_ = std::move(loaded);
    editing_ = false;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorPrefabPanel::capture(std::vector<std::byte>& out, std::string* error) const {
    return prefab_.encode(out, error);
}

bool EditorPrefabPanel::restore(const std::span<const std::byte> bytes, std::string* error) {
    hbn::scene::Prefab loaded;
    if (!hbn::scene::Prefab::decode(bytes, loaded, error)) {
        return false;
    }
    prefab_ = std::move(loaded);
    editing_ = false;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorPrefabPanel::applyInstanceOverrides(hbn::World& world,
                                               const hbn::PersistentId instanceRoot,
                                               hbn::scene::PrefabOverrideStats* stats,
                                               std::string* error) {
    if (editing_) {
        if (error != nullptr) {
            *error = "exit prefab edit before applying an instance";
        }
        return false;
    }
    return prefab_.applyInstanceOverrides(world, instanceRoot, stats, error);
}

bool EditorPrefabPanel::revertInstanceOverrides(hbn::World& world,
                                                const hbn::PersistentId instanceRoot,
                                                hbn::scene::PrefabOverrideStats* stats,
                                                std::string* error) const {
    if (editing_) {
        if (error != nullptr) {
            *error = "exit prefab edit before reverting an instance";
        }
        return false;
    }
    return prefab_.revertInstanceOverrides(world, instanceRoot, stats, error);
}

namespace {

bool readPrefabFile(const std::string& path, std::vector<std::byte>& bytes, std::string* error) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        if (error != nullptr) {
            *error = "could not read prefab file: " + path;
        }
        return false;
    }
    std::vector<char> chars;
    chars.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    bytes.resize(chars.size());
    for (std::size_t index = 0; index < chars.size(); ++index) {
        bytes[index] = static_cast<std::byte>(chars[index]);
    }
    return true;
}

std::vector<entt::entity> collectPanelSubtree(const hbn::World& world, const entt::entity root) {
    std::vector<entt::entity> result;
    for (const entt::entity entity : world.registry().view<const hbn::PersistentId>()) {
        entt::entity cursor = entity;
        std::unordered_set<entt::entity> visited;
        while (cursor != entt::null && visited.insert(cursor).second) {
            if (cursor == root) {
                result.push_back(entity);
                break;
            }
            const auto* parent = world.registry().try_get<hbn::Parent>(cursor);
            cursor = parent != nullptr ? parent->value : entt::null;
        }
    }
    return result;
}

bool isInsideNestedRoot(const hbn::World& world, entt::entity entity, entt::entity root,
                        const std::unordered_set<entt::entity>& nestedRoots) {
    entt::entity cursor = entity;
    std::unordered_set<entt::entity> visited;
    while (cursor != entt::null && visited.insert(cursor).second && cursor != root) {
        const auto* parent = world.registry().try_get<hbn::Parent>(cursor);
        cursor = parent != nullptr ? parent->value : entt::null;
        if (nestedRoots.contains(cursor)) {
            return true;
        }
    }
    return false;
}

} // namespace

bool EditorPrefabPanel::refreshNested(hbn::World& world, const hbn::PersistentId root,
                                      const std::string_view assetsRoot,
                                      EditorPrefabRefreshStats* stats, std::string* error) {
    EditorPrefabRefreshStats localStats;
    if (stats != nullptr) {
        *stats = {};
    }
    const entt::entity rootEntity = world.lookup(root);
    if (rootEntity == entt::null) {
        if (error != nullptr) {
            *error = "nested refresh root is invalid";
        }
        return false;
    }
    if (assetsRoot.empty()) {
        if (error != nullptr) {
            *error = "assets root is required to refresh nested prefabs";
        }
        return false;
    }

    const std::vector<entt::entity> subtree = collectPanelSubtree(world, rootEntity);
    struct Candidate {
        entt::entity entity = entt::null;
        hbn::PersistentId id{};
        hbn::asset::AssetGuid guid{};
    };
    std::vector<Candidate> candidates;
    std::unordered_set<entt::entity> candidateEntities;
    for (const entt::entity entity : subtree) {
        if (entity == rootEntity) {
            continue;
        }
        const auto* source = world.registry().try_get<hbn::PrefabSource>(entity);
        if (source == nullptr || !source->root || !source->guid.valid()) {
            continue;
        }
        const hbn::PersistentId id = world.persistentId(entity);
        if (id.valid()) {
            candidates.push_back(Candidate{entity, id, source->guid});
            candidateEntities.insert(entity);
        }
    }
    if (candidates.empty()) {
        if (error != nullptr) {
            *error = "no nested prefab instances found";
        }
        return false;
    }

    std::vector<Candidate> topLevel;
    for (const Candidate& candidate : candidates) {
        if (!isInsideNestedRoot(world, candidate.entity, rootEntity, candidateEntities)) {
            topLevel.push_back(candidate);
        }
    }

    std::unordered_map<std::string, std::unique_ptr<hbn::scene::Prefab>> templates;
    for (const EditorAssetView& file : EditorAssetBrowser::scanPrefabAssets(assetsRoot)) {
        std::vector<std::byte> bytes;
        std::string fileError;
        if (!readPrefabFile(file.path, bytes, &fileError)) {
            continue;
        }
        hbn::scene::Prefab prefab;
        if (!hbn::scene::Prefab::decode(bytes, prefab, &fileError) || !prefab.valid()) {
            continue;
        }
        const std::string key = prefab.sourceGuid().toHex();
        templates.try_emplace(key, std::make_unique<hbn::scene::Prefab>(std::move(prefab)));
    }

    struct Job {
        Candidate candidate;
        hbn::scene::Prefab* prefab = nullptr;
    };
    std::vector<Job> jobs;
    jobs.reserve(topLevel.size());
    for (const Candidate& candidate : topLevel) {
        const auto found = templates.find(candidate.guid.toHex());
        if (found == templates.end()) {
            if (error != nullptr) {
                *error = "nested prefab template not found: " + candidate.guid.toHex();
            }
            return false;
        }
        jobs.push_back(Job{candidate, found->second.get()});
    }

    for (const Job& job : jobs) {
        hbn::PersistentId newRoot;
        hbn::scene::PrefabInstanceStats instanceStats;
        std::string rebuildError;
        if (!job.prefab->rebuildInstance(world, job.candidate.id, &newRoot, &instanceStats,
                                         &rebuildError)) {
            if (error != nullptr) {
                *error = "nested prefab rebuild failed: " + rebuildError;
            }
            return false;
        }
        ++localStats.nested;
        localStats.entities += instanceStats.entities;
        localStats.components += instanceStats.components;
    }

    if (stats != nullptr) {
        *stats = localStats;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorPrefabPanel::beginEdit(std::string* error) {
    if (!prefab_.valid() || prefab_.world() == nullptr ||
        prefab_.world()->lookup(prefab_.rootSourceId()) == entt::null) {
        if (error != nullptr) {
            *error = "create or load a valid prefab first";
        }
        return false;
    }
    editing_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorPrefabPanel::rebuildInstance(hbn::World& world, const hbn::PersistentId instanceRoot,
                                        hbn::PersistentId* outRoot,
                                        hbn::scene::PrefabInstanceStats* stats,
                                        std::string* error) const {
    if (editing_) {
        if (error != nullptr) {
            *error = "exit prefab edit before rebuilding an instance";
        }
        return false;
    }
    return prefab_.rebuildInstance(world, instanceRoot, outRoot, stats, error);
}

void EditorPrefabPanel::endEdit() noexcept { editing_ = false; }

bool EditorPrefabPanel::editing() const noexcept { return editing_; }

hbn::World* EditorPrefabPanel::editWorld() noexcept { return editing_ ? prefab_.world() : nullptr; }

const hbn::World* EditorPrefabPanel::editWorld() const noexcept {
    return editing_ ? prefab_.world() : nullptr;
}

hbn::PersistentId EditorPrefabPanel::editRoot() const noexcept {
    return editing_ ? prefab_.rootSourceId() : hbn::PersistentId::invalid();
}

void EditorPrefabPanel::clear() {
    editing_ = false;
    prefab_ = hbn::scene::Prefab{};
}

bool EditorPrefabPanel::hasPrefab() const noexcept { return prefab_.valid(); }

std::size_t EditorPrefabPanel::entityCount() const noexcept { return prefab_.entityCount(); }

} // namespace hbn::editor
