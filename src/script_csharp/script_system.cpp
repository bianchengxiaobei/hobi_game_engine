#include <hbn/script_csharp/script_system.hpp>

#include <hbn/scene/components.hpp>
#include <hbn/script_csharp/property_bag.hpp>
#include <hbn/world/world.hpp>

#include <string_view>
#include <utility>

namespace hbn::script {
namespace {

constexpr std::string_view kSyntheticAudioMetadataClass = "HBN.AudioMetadata";

std::uint32_t entityKey(const entt::entity entity) noexcept {
    return static_cast<std::uint32_t>(entity);
}

} // namespace

ScriptUpdateSystem::ScriptUpdateSystem(ScriptService& service) : service_(&service) {}

ScriptUpdateSystem::~ScriptUpdateSystem() {
    for (const auto& [entity, binding] : instances_) {
        (void)entity;
        service_->destroyInstance(binding.handle);
    }
}

bool ScriptUpdateSystem::update(World& world, const float deltaSeconds, const std::uint64_t frame,
                                const bool late, std::string* error) {
    service_->setWorld(&world);
    const std::uint64_t revision = service_->revision();
    if (revision != revision_) {
        failed_.clear();
        revision_ = revision;
    }
    lastError_.clear();
    bool ok = true;
    std::unordered_set<std::uint32_t> live;
    std::unordered_set<std::uint32_t> seen;

    auto view = world.registry().view<hbn::Script>();
    for (const entt::entity entity : view) {
        const hbn::Script& component = view.get<hbn::Script>(entity);
        const std::uint32_t key = entityKey(entity);
        const bool runnable = component.language == ScriptLanguage::CSharp &&
                              !component.className.empty() &&
                              component.className != kSyntheticAudioMetadataClass;

        if (!runnable) {
            const auto existing = instances_.find(key);
            if (existing != instances_.end()) {
                service_->destroyInstance(existing->second.handle);
                instances_.erase(existing);
            }
            failed_.erase(key);
            continue;
        }

        seen.insert(key);
        if (world.registry().try_get<ScriptState>(entity) == nullptr) {
            world.registry().emplace<ScriptState>(entity);
        }
        auto binding = instances_.find(key);
        if (binding != instances_.end() && binding->second.className != component.className) {
            service_->destroyInstance(binding->second.handle);
            instances_.erase(binding);
            failed_.erase(key);
            binding = instances_.end();
        }

        if (binding == instances_.end()) {
            if (!component.enabled || failed_.find(key) != failed_.end()) {
                continue;
            }

            std::string createError;
            const int handle = service_->createInstance(
                component.className, world.persistentId(entity).value, &createError);
            if (handle <= 0) {
                failed_.insert(key);
                lastError_ = std::move(createError);
                ok = false;
                continue;
            }
            binding =
                instances_.emplace(key, ScriptSystemBinding{handle, component.className}).first;
            const auto* savedState = world.registry().try_get<ScriptState>(entity);
            if (savedState != nullptr && !savedState->blob.empty()) {
                if (const auto bag = PropertyBag::deserialize(savedState->blob)) {
                    service_->restoreState(handle, *bag);
                }
            }
        }

        live.insert(key);
        if (!component.enabled) {
            continue;
        }

        std::string updateError;
        if (!service_->updateInstance(binding->second.handle, deltaSeconds, frame, late,
                                      &updateError)) {
            lastError_ = std::move(updateError);
            ok = false;
        }
    }

    for (auto it = instances_.begin(); it != instances_.end();) {
        if (live.find(it->first) == live.end()) {
            service_->destroyInstance(it->second.handle);
            it = instances_.erase(it);
        } else {
            ++it;
        }
    }

    for (auto it = failed_.begin(); it != failed_.end();) {
        if (seen.find(*it) == seen.end()) {
            it = failed_.erase(it);
        } else {
            ++it;
        }
    }

    if (!ok && error != nullptr) {
        *error = lastError_;
    }
    return ok;
}

std::size_t ScriptUpdateSystem::activeCount() const noexcept { return instances_.size(); }

int ScriptUpdateSystem::instanceHandle(const entt::entity entity) const noexcept {
    const auto binding = instances_.find(entityKey(entity));
    return binding != instances_.end() ? binding->second.handle : -1;
}

const std::string& ScriptUpdateSystem::lastError() const noexcept { return lastError_; }

ScriptSystemHandles attachScriptSystems(World& world, ScriptUpdateSystem& system,
                                        const int priority) {
    SystemAccess access;
    access.write<hbn::Script>();

    ScriptSystemHandles handles;
    handles.update =
        world.scheduler().add(FramePhase::Update, "hbn.script.update", access, priority,
                              [&system](World& current, const float deltaSeconds) {
                                  system.update(current, deltaSeconds, 0, false, nullptr);
                              });
    handles.lateUpdate =
        world.scheduler().add(FramePhase::LateUpdate, "hbn.script.late_update", access, priority,
                              [&system](World& current, const float deltaSeconds) {
                                  system.update(current, deltaSeconds, 0, true, nullptr);
                              });
    return handles;
}

void detachScriptSystems(World& world, const ScriptSystemHandles handles) noexcept {
    if (handles.update != 0) {
        world.scheduler().remove(handles.update);
    }
    if (handles.lateUpdate != 0) {
        world.scheduler().remove(handles.lateUpdate);
    }
}

} // namespace hbn::script
