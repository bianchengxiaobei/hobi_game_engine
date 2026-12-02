#include <hbn/editor/editor_scene_document.hpp>

#include <hbn/asset/asset.hpp>
#include <hbn/platform/platform.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/scene/scene_loader.hpp>
#include <hbn/scene/scene_writer.hpp>
#include <hbn/scene/vfx_components.hpp>
#include <hbn/world/components.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

void clearError(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

char lowerAscii(const char value) {
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
}

bool containsFold(const std::string& text, const std::string& needle) {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > text.size()) {
        return false;
    }
    for (std::size_t index = 0; index + needle.size() <= text.size(); ++index) {
        bool match = true;
        for (std::size_t offset = 0; offset < needle.size(); ++offset) {
            if (lowerAscii(text[index + offset]) != lowerAscii(needle[offset])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

std::string entityName(const hbn::World& world, const entt::entity entity) {
    const auto* name = world.registry().try_get<hbn::Name>(entity);
    if (name == nullptr || name->value.empty()) {
        return "<entity>";
    }
    return name->value;
}

std::string entityLabel(const hbn::World& world, const entt::entity entity,
                        const hbn::PersistentId id) {
    const auto* name = world.registry().try_get<hbn::Name>(entity);
    if (name != nullptr && !name->value.empty()) {
        return name->value;
    }
    return "entity " + std::to_string(id.value);
}

void addIssue(SceneValidationReport& report, std::string code, std::string message,
              const hbn::PersistentId entity = {}) {
    report.issues.push_back(SceneValidationIssue{SceneIssueSeverity::Error, std::move(code),
                                                 std::move(message), entity});
}

void addComponentIfPresent(const entt::registry& registry, const entt::entity entity,
                           std::vector<std::string>& components) {
    components.clear();
    const auto add = [&components](const bool present, const char* name) {
        if (present) {
            components.emplace_back(name);
        }
    };

    add(registry.try_get<hbn::Name>(entity) != nullptr, "Name");
    add(registry.try_get<hbn::Layer>(entity) != nullptr, "Layer");
    add(registry.try_get<hbn::Disabled>(entity) != nullptr, "Disabled");
    add(registry.try_get<hbn::LocalTransform>(entity) != nullptr, "LocalTransform");
    add(registry.try_get<hbn::Camera>(entity) != nullptr, "Camera");
    add(registry.try_get<hbn::Light>(entity) != nullptr, "Light");
    add(registry.try_get<hbn::MeshRenderer>(entity) != nullptr, "MeshRenderer");
    add(registry.try_get<hbn::SpriteRenderer>(entity) != nullptr, "SpriteRenderer");
    add(registry.try_get<hbn::SpriteMask>(entity) != nullptr, "SpriteMask");
    add(registry.try_get<hbn::Decal>(entity) != nullptr, "Decal");
    add(registry.try_get<hbn::ReflectionProbe>(entity) != nullptr, "ReflectionProbe");
    add(registry.try_get<hbn::LocalFogVolume>(entity) != nullptr, "LocalFogVolume");
    add(registry.try_get<hbn::AudioSource>(entity) != nullptr, "AudioSource");
    add(registry.try_get<hbn::VideoPlayer>(entity) != nullptr, "VideoPlayer");
    add(registry.try_get<hbn::AudioListener>(entity) != nullptr, "AudioListener");
    add(registry.try_get<hbn::AudioReverbZone>(entity) != nullptr, "AudioReverbZone");
    add(registry.try_get<hbn::RigidBody>(entity) != nullptr, "RigidBody");
    add(registry.try_get<hbn::Collider>(entity) != nullptr, "Collider");
    add(registry.try_get<hbn::CharacterController>(entity) != nullptr, "CharacterController");
    add(registry.try_get<hbn::MeshCollision>(entity) != nullptr, "MeshCollision");
    add(registry.try_get<hbn::CompoundCollider>(entity) != nullptr, "CompoundCollider");
    add(registry.try_get<hbn::Script>(entity) != nullptr, "Script");
    add(registry.try_get<hbn::AnimationPlayer>(entity) != nullptr, "AnimationPlayer");
    add(registry.try_get<hbn::AnimationBlendTree>(entity) != nullptr, "AnimationBlendTree");
    add(registry.try_get<hbn::vfx::VfxEmitter>(entity) != nullptr, "VfxEmitter");
    add(registry.try_get<hbn::PrefabSource>(entity) != nullptr, "PrefabSource");
}

void validateDocument(const hbn::World& world, const scene::SceneSettingsReferences& settings,
                      const asset::AssetService* assets, SceneValidationReport& report) {
    report.issues.clear();
    const entt::registry& registry = world.registry();

    std::unordered_map<entt::entity, hbn::PersistentId> entities;
    std::unordered_set<hbn::PersistentId::Value> ids;
    for (const auto [entity, id] : registry.view<const hbn::PersistentId>().each()) {
        if (!id.valid()) {
            addIssue(report, "invalid_persistent_id",
                     entityName(world, entity) + " has an invalid persistent id");
            continue;
        }
        if (!ids.insert(id.value).second) {
            addIssue(report, "duplicate_persistent_id",
                     "duplicate persistent id " + std::to_string(id.value), id);
        }
        entities.emplace(entity, id);
    }

    for (const auto& [entity, id] : entities) {
        const auto* parent = registry.try_get<hbn::Parent>(entity);
        if (parent != nullptr && parent->value != entt::null) {
            if (!registry.valid(parent->value) || entities.find(parent->value) == entities.end()) {
                addIssue(report, "invalid_parent",
                         entityLabel(world, entity, id) + " references a missing parent", id);
            }
        }

        const auto* children = registry.try_get<hbn::Children>(entity);
        if (children != nullptr) {
            for (const entt::entity child : children->value) {
                if (!registry.valid(child) || entities.find(child) == entities.end()) {
                    addIssue(report, "invalid_child",
                             entityLabel(world, entity, id) + " references a missing child", id);
                }
            }
        }

        std::unordered_set<entt::entity> visited;
        entt::entity cursor = entity;
        while (cursor != entt::null && registry.valid(cursor)) {
            if (!visited.insert(cursor).second) {
                addIssue(report, "hierarchy_cycle",
                         entityLabel(world, entity, id) + " participates in a hierarchy cycle", id);
                break;
            }
            const auto* parentOfCursor = registry.try_get<hbn::Parent>(cursor);
            if (parentOfCursor == nullptr || parentOfCursor->value == entt::null) {
                break;
            }
            cursor = parentOfCursor->value;
        }
    }

    if (assets != nullptr) {
        const auto checkGuid = [&](const asset::AssetGuid& guid, std::string field,
                                   const hbn::PersistentId entity) {
            if (!guid.valid()) {
                return;
            }
            if (!assets->findByGuid(guid)) {
                addIssue(report, "missing_asset",
                         "missing asset for " + std::move(field) + ": " + guid.toHex(), entity);
            }
        };

        for (const auto& [entity, id] : entities) {
            if (const auto* mesh = registry.try_get<hbn::MeshRenderer>(entity)) {
                checkGuid(mesh->mesh, "MeshRenderer.mesh", id);
                checkGuid(mesh->lightmapAtlas, "MeshRenderer.lightmapAtlas", id);
                for (std::size_t index = 0; index < mesh->materials.size(); ++index) {
                    checkGuid(mesh->materials[index],
                              "MeshRenderer.materials[" + std::to_string(index) + "]", id);
                }
            }
            if (const auto* sprite = registry.try_get<hbn::SpriteRenderer>(entity)) {
                checkGuid(sprite->sprite, "SpriteRenderer.sprite", id);
            }
            if (const auto* mask = registry.try_get<hbn::SpriteMask>(entity)) {
                checkGuid(mask->sprite, "SpriteMask.sprite", id);
            }
            if (const auto* light = registry.try_get<hbn::Light>(entity)) {
                checkGuid(light->cookie, "Light.cookie", id);
                checkGuid(light->ies, "Light.ies", id);
            }
            if (const auto* audio = registry.try_get<hbn::AudioSource>(entity)) {
                checkGuid(audio->clip, "AudioSource.clip", id);
            }
            if (const auto* video = registry.try_get<hbn::VideoPlayer>(entity)) {
                checkGuid(video->clip, "VideoPlayer.clip", id);
            }
            if (const auto* animation = registry.try_get<hbn::AnimationPlayer>(entity)) {
                for (std::size_t index = 0; index < animation->clips.size(); ++index) {
                    checkGuid(animation->clips[index],
                              "AnimationPlayer.clips[" + std::to_string(index) + "]", id);
                }
            }
            if (const auto* script = registry.try_get<hbn::Script>(entity)) {
                checkGuid(script->script, "Script.script", id);
            }
            if (const auto* prefab = registry.try_get<hbn::PrefabSource>(entity)) {
                checkGuid(prefab->guid, "PrefabSource.guid", id);
            }
            if (const auto* decal = registry.try_get<hbn::Decal>(entity)) {
                checkGuid(decal->albedo, "Decal.albedo", id);
                checkGuid(decal->normal, "Decal.normal", id);
                checkGuid(decal->mask, "Decal.mask", id);
            }
            if (const auto* probe = registry.try_get<hbn::ReflectionProbe>(entity)) {
                checkGuid(probe->image, "ReflectionProbe.image", id);
            }
            if (const auto* fog = registry.try_get<hbn::LocalFogVolume>(entity)) {
                checkGuid(fog->mask, "LocalFogVolume.mask", id);
            }
        }

        checkGuid(settings.pipelineSettings, "scene.pipelineSettings", {});
        checkGuid(settings.frameSettings, "scene.frameSettings", {});
        checkGuid(settings.postProcessProfile, "scene.postProcessProfile", {});
        checkGuid(settings.shadowSettings, "scene.shadowSettings", {});
        checkGuid(settings.volumetricFogProfile, "scene.volumetricFogProfile", {});
    }

    std::sort(report.issues.begin(), report.issues.end(),
              [](const SceneValidationIssue& left, const SceneValidationIssue& right) {
                  if (left.entity.value != right.entity.value) {
                      return left.entity.value < right.entity.value;
                  }
                  if (left.code != right.code) {
                      return left.code < right.code;
                  }
                  return left.message < right.message;
              });
}

} // namespace

struct SceneDocument::Impl {
    std::unique_ptr<hbn::World> world = std::make_unique<hbn::World>();
    scene::SceneSettingsReferences settings;
    std::string path;
    const asset::AssetService* assets = nullptr;
};

std::size_t SceneValidationReport::errorCount() const noexcept {
    return static_cast<std::size_t>(
        std::count_if(issues.begin(), issues.end(), [](const SceneValidationIssue& issue) {
            return issue.severity == SceneIssueSeverity::Error;
        }));
}

std::size_t SceneValidationReport::warningCount() const noexcept {
    return static_cast<std::size_t>(
        std::count_if(issues.begin(), issues.end(), [](const SceneValidationIssue& issue) {
            return issue.severity == SceneIssueSeverity::Warning;
        }));
}

bool SceneValidationReport::ok() const noexcept { return errorCount() == 0; }

SceneDocument::SceneDocument() : impl_(std::make_unique<Impl>()) {}
SceneDocument::~SceneDocument() = default;
SceneDocument::SceneDocument(SceneDocument&&) noexcept = default;
SceneDocument& SceneDocument::operator=(SceneDocument&&) noexcept = default;

void SceneDocument::createNew() {
    auto world = std::make_unique<hbn::World>();
    hbn::World* target = world.get();

    const hbn::PersistentId root =
        target->commands().create({}, [target](const entt::entity entity) {
            target->registry().emplace<hbn::Name>(entity, hbn::Name{"Scene"});
        });
    target->endFrame(0.0F);

    target->commands().create(root, [target, root](const entt::entity entity) {
        target->registry().emplace<hbn::Name>(entity, hbn::Name{"Player"});
        target->registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
        const entt::entity parent = target->lookup(root);
        if (parent != entt::null) {
            auto& children = target->registry().get_or_emplace<hbn::Children>(parent);
            children.value.push_back(entity);
        }
    });
    target->endFrame(0.0F);

    impl_->world = std::move(world);
    impl_->settings = {};
    impl_->path.clear();
    resetIds();
}

bool SceneDocument::load(const std::string_view path, const asset::AssetService& assets,
                         std::string* error) {
    const auto files = platform::createFileSystem();
    if (files == nullptr) {
        setError(error, "failed to create file system");
        return false;
    }
    return loadInternal(path, *files, &assets, error);
}

bool SceneDocument::load(const std::string_view path, std::string* error) {
    const auto files = platform::createFileSystem();
    if (files == nullptr) {
        setError(error, "failed to create file system");
        return false;
    }
    return loadInternal(path, *files, nullptr, error);
}

bool SceneDocument::load(const std::string_view path, platform::IFileSystem& files,
                         const asset::AssetService& assets, std::string* error) {
    return loadInternal(path, files, &assets, error);
}

bool SceneDocument::load(const std::string_view path, platform::IFileSystem& files,
                         std::string* error) {
    return loadInternal(path, files, nullptr, error);
}

bool SceneDocument::loadInternal(const std::string_view path, platform::IFileSystem& files,
                                 const asset::AssetService* assets, std::string* error) {
    if (path.empty()) {
        setError(error, "scene file path is empty");
        return false;
    }

    auto bytes = files.readFile(path);
    if (!bytes) {
        setError(error, bytes.error());
        return false;
    }

    scene::SceneData data;
    std::string message;
    if (!scene::SceneLoader::decode(bytes.value(), data, &message)) {
        setError(error, std::move(message));
        return false;
    }

    auto world = std::make_unique<hbn::World>();
    scene::SceneLoader loader;
    if (!loader.instantiate(data, *world, &message)) {
        setError(error, std::move(message));
        return false;
    }

    impl_->world = std::move(world);
    impl_->settings = data.settings();
    impl_->path = std::string(path);
    impl_->assets = assets;
    resetIds();
    clearError(error);
    return true;
}

bool SceneDocument::save(const std::string_view path, std::string* error) {
    const auto files = platform::createFileSystem();
    if (files == nullptr) {
        setError(error, "failed to create file system");
        return false;
    }
    return saveInternal(path, *files, error);
}

bool SceneDocument::save(const std::string_view path, platform::IFileSystem& files,
                         std::string* error) {
    return saveInternal(path, files, error);
}

bool SceneDocument::saveInternal(const std::string_view path, platform::IFileSystem& files,
                                 std::string* error) {
    if (path.empty()) {
        setError(error, "scene file path is empty");
        return false;
    }

    const std::filesystem::path target{std::string(path)};
    const std::filesystem::path parent = target.parent_path();
    if (!parent.empty()) {
        const auto created = files.createDirectories(parent.string());
        if (!created) {
            setError(error, created.error());
            return false;
        }
    }

    std::string message;
    if (!scene::SceneWriter::save(*impl_->world, impl_->settings, path, files, &message)) {
        setError(error, std::move(message));
        return false;
    }

    impl_->path = std::string(path);
    clearError(error);
    return true;
}

hbn::World& SceneDocument::world() noexcept { return *impl_->world; }

const hbn::World& SceneDocument::world() const noexcept { return *impl_->world; }

scene::SceneSettingsReferences& SceneDocument::settings() noexcept { return impl_->settings; }

const scene::SceneSettingsReferences& SceneDocument::settings() const noexcept {
    return impl_->settings;
}

const std::string& SceneDocument::path() const noexcept { return impl_->path; }

void SceneDocument::resetIds() noexcept {
    hbn::PersistentId::Value highest = 0;
    for (const auto [entity, id] :
         impl_->world->registry().view<const hbn::PersistentId>().each()) {
        (void)entity;
        highest = std::max(highest, id.value);
    }
    if (highest != 0) {
        impl_->world->commands().reserveIdsThrough(highest);
    }
}

SceneDescription SceneDocument::describe(const SceneDescribeOptions& options) const {
    struct Row {
        entt::entity entity = entt::null;
        hbn::PersistentId id{};
        hbn::PersistentId parent{};
        std::string name;
        int depth = 0;
        bool disabled = false;
        std::vector<hbn::PersistentId> children;
    };

    const hbn::World& world = *impl_->world;
    const entt::registry& registry = world.registry();

    std::vector<Row> rows;
    for (const auto [entity, id] : registry.view<const hbn::PersistentId>().each()) {
        if (!id.valid()) {
            continue;
        }
        Row row;
        row.entity = entity;
        row.id = id;
        row.name = entityName(world, entity);
        row.disabled = registry.try_get<hbn::Disabled>(entity) != nullptr;
        if (const auto* parent = registry.try_get<hbn::Parent>(entity);
            parent != nullptr && parent->value != entt::null) {
            const hbn::PersistentId parentId = world.persistentId(parent->value);
            if (parentId.valid()) {
                row.parent = parentId;
            }
        }
        rows.push_back(std::move(row));
    }

    std::sort(rows.begin(), rows.end(),
              [](const Row& left, const Row& right) { return left.id.value < right.id.value; });

    std::unordered_map<entt::entity, std::size_t> rowIndex;
    rowIndex.reserve(rows.size());
    for (std::size_t index = 0; index < rows.size(); ++index) {
        rowIndex.emplace(rows[index].entity, index);
    }

    for (Row& row : rows) {
        const auto* parent = registry.try_get<hbn::Parent>(row.entity);
        if (parent == nullptr || parent->value == entt::null) {
            continue;
        }
        const auto found = rowIndex.find(parent->value);
        if (found != rowIndex.end()) {
            rows[found->second].children.push_back(row.id);
        }
    }

    for (Row& row : rows) {
        std::unordered_set<entt::entity> visited;
        entt::entity cursor = row.entity;
        while (cursor != entt::null && registry.valid(cursor)) {
            if (!visited.insert(cursor).second) {
                break;
            }
            const auto* parent = registry.try_get<hbn::Parent>(cursor);
            if (parent == nullptr || parent->value == entt::null) {
                break;
            }
            cursor = parent->value;
            ++row.depth;
        }
    }

    SceneDescription description;
    description.path = impl_->path;
    description.offset = options.offset;
    description.limit = options.limit;
    description.settings = impl_->settings;

    std::vector<std::size_t> visible;
    visible.reserve(rows.size());
    for (std::size_t index = 0; index < rows.size(); ++index) {
        if (options.filter.empty() || containsFold(rows[index].name, options.filter)) {
            visible.push_back(index);
        }
    }
    description.totalEntities = visible.size();

    const std::size_t start = std::min(options.offset, visible.size());
    const std::size_t requested =
        options.limit == 0 ? visible.size() : std::min(options.limit, visible.size());
    const std::size_t count = std::min(requested, visible.size() - start);
    description.entities.reserve(count);
    for (std::size_t index = start; index < start + count; ++index) {
        const Row& row = rows[visible[index]];
        SceneEntityDescription entity;
        entity.id = row.id;
        entity.parent = row.parent;
        entity.name = row.name;
        entity.depth = row.depth;
        entity.disabled = row.disabled;
        entity.children = row.children;
        if (options.includeComponents) {
            addComponentIfPresent(registry, row.entity, entity.components);
        }
        description.entities.push_back(std::move(entity));
    }

    return description;
}

bool SceneDocument::validate(SceneValidationReport& report) const {
    validateDocument(*impl_->world, impl_->settings, impl_->assets, report);
    return report.ok();
}

bool SceneDocument::validate(const asset::AssetService& assets,
                             SceneValidationReport& report) const {
    validateDocument(*impl_->world, impl_->settings, &assets, report);
    return report.ok();
}

} // namespace hbn::editor
