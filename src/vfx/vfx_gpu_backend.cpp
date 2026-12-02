#include "vfx_gpu_backend.hpp"

#include <filesystem>
#include <utility>

#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)

#include <hbn/render/render_device.hpp>
#include <render/passes/forward_renderer.h>
#include <render/scene/render_scene.h>

namespace hbn::vfx {
namespace {

hbg::render::VfxPropertyKind toHdrpPropertyKind(const VfxPropertyKind kind) {
    switch (kind) {
    case VfxPropertyKind::Float:
        return hbg::render::VfxPropertyKind::Float;
    case VfxPropertyKind::Vector2:
        return hbg::render::VfxPropertyKind::Vector2;
    case VfxPropertyKind::Vector3:
        return hbg::render::VfxPropertyKind::Vector3;
    case VfxPropertyKind::Vector4:
        return hbg::render::VfxPropertyKind::Vector4;
    case VfxPropertyKind::Color:
        return hbg::render::VfxPropertyKind::Color;
    }
    return hbg::render::VfxPropertyKind::Float;
}

hbg::render::VfxInstance toHdrpInstance(const VfxGpuInstance& source) {
    hbg::render::VfxInstance instance;
    instance.name = source.name;
    instance.asset = std::filesystem::path(source.assetPath);
    instance.hasWorldTransform = source.hasWorldTransform;
    instance.worldTransform = source.worldTransform;
    instance.enabled = source.enabled;
    instance.playOnAwake = source.playOnAwake;
    instance.playRate = source.playRate;
    instance.randomSeed = source.randomSeed;
    instance.properties.reserve(source.properties.size());
    for (const VfxGpuProperty& property : source.properties) {
        hbg::render::VfxPropertyValue value;
        value.name = property.name;
        value.kind = toHdrpPropertyKind(property.kind);
        value.values = property.values;
        instance.properties.push_back(std::move(value));
    }
    return instance;
}

class HdrpVfxGpuBackend final : public VfxGpuBackend {
  public:
    explicit HdrpVfxGpuBackend(hbg::render::ForwardRenderer& renderer) : renderer_(&renderer) {}

    const char* name() const noexcept override { return "hdrp"; }

    bool create(const VfxGpuInstance& instance, std::uint64_t& handle,
                std::string* error) override {
        std::string localError;
        const bool created =
            renderer_->createVfxInstance(toHdrpInstance(instance), handle, localError);
        if (!created && error != nullptr) {
            *error = std::move(localError);
        }
        return created;
    }

    bool update(const std::uint64_t handle, const VfxGpuInstance& instance,
                std::string* error) override {
        std::string localError;
        const bool updated =
            renderer_->updateVfxInstance(handle, toHdrpInstance(instance), localError);
        if (!updated && error != nullptr) {
            *error = std::move(localError);
        }
        return updated;
    }

    bool destroy(const std::uint64_t handle, std::string* error) override {
        std::string localError;
        const bool destroyed = renderer_->destroyVfxInstance(handle, localError);
        if (!destroyed && error != nullptr) {
            *error = std::move(localError);
        }
        return destroyed;
    }

    bool restart(const std::uint64_t handle, std::string* error) override {
        std::string localError;
        const bool restarted = renderer_->restartVfx(handle, localError);
        if (!restarted && error != nullptr) {
            *error = std::move(localError);
        }
        return restarted;
    }

    bool step(const std::uint64_t handle, std::string* error) override {
        std::string localError;
        const bool stepped = renderer_->stepVfx(handle, localError);
        if (!stepped && error != nullptr) {
            *error = std::move(localError);
        }
        return stepped;
    }

    bool setPaused(const std::uint64_t handle, const bool paused, std::string* error) override {
        std::string localError;
        const bool updated = renderer_->setVfxPaused(handle, paused, localError);
        if (!updated && error != nullptr) {
            *error = std::move(localError);
        }
        return updated;
    }

    bool setPlayRate(const std::uint64_t handle, const float playRate,
                     std::string* error) override {
        std::string localError;
        const bool updated = renderer_->setVfxPlayRate(handle, playRate, localError);
        if (!updated && error != nullptr) {
            *error = std::move(localError);
        }
        return updated;
    }

    bool reloadAsset(const std::string& assetPath, std::string* error) override {
        std::string localError;
        const bool reloaded =
            renderer_->reloadVfxAsset(std::filesystem::path(assetPath), localError);
        if (!reloaded && error != nullptr) {
            *error = std::move(localError);
        }
        return reloaded;
    }

  private:
    hbg::render::ForwardRenderer* renderer_ = nullptr;
};

} // namespace

std::unique_ptr<VfxGpuBackend> makeVfxGpuBackend(render::RenderDevice* device) {
    if (device == nullptr) {
        return nullptr;
    }
    hbg::render::ForwardRenderer* renderer = device->forwardRenderer();
    if (renderer == nullptr) {
        return nullptr;
    }
    return std::make_unique<HdrpVfxGpuBackend>(*renderer);
}

} // namespace hbn::vfx

#elif defined(HBN_HAS_ECS_VFX)

#include <hbn/core/log.hpp>
#include <hbn/render/render_device.hpp>
#include <render/passes/forward_renderer.h>
#include <render/vfx/hbg_vfx_backend.h>
#include <vfx/asset.h>
#include <vfx/runtime.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>

namespace hbn::vfx {
namespace {

::vfx::Mat4 toVfxMatrix(const Mat4& source) {
    ::vfx::Mat4 result;
    for (std::size_t index = 0; index < 16; ++index) {
        result.m[index] = source.values[index];
    }
    return result;
}

::vfx::Vec3 toVfxVec3(const Vec3& source) { return ::vfx::Vec3{source.x, source.y, source.z}; }

::vfx::PropertyValue toVfxProperty(const VfxGpuProperty& source) {
    ::vfx::PropertyValue result;
    switch (source.kind) {
    case VfxPropertyKind::Float:
        result.type = ::vfx::PropertyType::Float;
        break;
    case VfxPropertyKind::Vector2:
        result.type = ::vfx::PropertyType::Vector2;
        break;
    case VfxPropertyKind::Vector3:
        result.type = ::vfx::PropertyType::Vector3;
        break;
    case VfxPropertyKind::Vector4:
        result.type = ::vfx::PropertyType::Vector4;
        break;
    case VfxPropertyKind::Color:
        result.type = ::vfx::PropertyType::Color;
        break;
    }
    result.f = source.values;
    return result;
}

class EcsVfxGpuBackend final : public VfxGpuBackend {
  public:
    EcsVfxGpuBackend(hbg::render::ForwardRenderer& renderer, hbg::gfx::ResourceManager& resources)
        : renderer_(&renderer),
          backend_(std::make_unique<hbg::vfxbridge::HbgVfxBackend>(resources)) {
        runtime_ = std::make_unique<::vfx::Runtime>(backend_->device(), &backend_->shading());
        runtime_->setErrorCallback([](const std::string_view message) {
            HBN_LOG_WARN("vfx") << "GPU VFX runtime: " << message;
        });
        renderer_->setExternalVfxPassCallback(
            [this](const hbg::render::ExternalVfxPassContext& context) { render(context); });
    }

    ~EcsVfxGpuBackend() override {
        if (renderer_ != nullptr) {
            renderer_->setExternalVfxPassCallback({});
        }
    }

    const char* name() const noexcept override { return "ecs"; }

    bool create(const VfxGpuInstance& instance, std::uint64_t& handle,
                std::string* error) override {
        handle = 0;
        std::shared_ptr<const ::vfx::Asset> asset = loadAsset(instance.assetPath, error);
        if (asset == nullptr) {
            return false;
        }
        ::vfx::Effect* effect = runtime_->createEffect(*asset, makeDesc(instance), error);
        if (effect == nullptr) {
            return false;
        }
        applyProperties(*effect, instance);
        effect->setPlayRate(instance.playRate);
        if (instance.enabled && instance.playOnAwake) {
            effect->play();
        } else {
            effect->pause();
        }
        handle = nextHandle_++;
        EffectEntry entry;
        entry.effect = effect;
        entry.instance = instance;
        effects_.emplace(handle, std::move(entry));
        return true;
    }

    bool update(const std::uint64_t handle, const VfxGpuInstance& instance,
                std::string* error) override {
        auto it = effects_.find(handle);
        if (it == effects_.end()) {
            if (error != nullptr) {
                *error = "VFX ECS instance handle is not registered";
            }
            return false;
        }
        EffectEntry& entry = it->second;
        if (entry.instance.assetPath != instance.assetPath) {
            if (error != nullptr) {
                *error = "VFX ECS instance asset changes require destroy/create";
            }
            return false;
        }
        if (entry.instance.randomSeed != instance.randomSeed) {
            std::shared_ptr<const ::vfx::Asset> asset = loadAsset(instance.assetPath, error, true);
            if (asset == nullptr) {
                return false;
            }
            ::vfx::Effect* replacement =
                runtime_->reloadEffect(entry.effect, *asset, makeDesc(instance), error);
            if (replacement == nullptr) {
                return false;
            }
            entry.effect = replacement;
        }
        entry.instance = instance;
        entry.effect->setTransform(toVfxMatrix(instance.worldTransform));
        entry.effect->setPlayRate(instance.playRate);
        applyProperties(*entry.effect, instance);
        if (instance.enabled) {
            entry.effect->play();
        } else {
            entry.effect->pause();
        }
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    bool destroy(const std::uint64_t handle, std::string* error) override {
        auto it = effects_.find(handle);
        if (it == effects_.end()) {
            if (error != nullptr) {
                *error = "VFX ECS instance handle is not registered";
            }
            return false;
        }
        runtime_->destroyEffect(it->second.effect);
        effects_.erase(it);
        return true;
    }

    bool restart(const std::uint64_t handle, std::string* error) override {
        ::vfx::Effect* effect = find(handle, error);
        if (effect == nullptr) {
            return false;
        }
        effect->reset();
        effect->play();
        return true;
    }

    bool step(const std::uint64_t handle, std::string* error) override {
        ::vfx::Effect* effect = find(handle, error);
        if (effect == nullptr) {
            return false;
        }
        effect->advanceOneFrame();
        return true;
    }

    bool setPaused(const std::uint64_t handle, const bool paused, std::string* error) override {
        ::vfx::Effect* effect = find(handle, error);
        if (effect == nullptr) {
            return false;
        }
        if (paused) {
            effect->pause();
        } else {
            effect->play();
        }
        return true;
    }

    bool setPlayRate(const std::uint64_t handle, const float playRate,
                     std::string* error) override {
        ::vfx::Effect* effect = find(handle, error);
        if (effect == nullptr) {
            return false;
        }
        effect->setPlayRate(playRate);
        return true;
    }

    bool reloadAsset(const std::string& assetPath, std::string* error) override {
        assets_.erase(assetPath);
        std::shared_ptr<const ::vfx::Asset> asset = loadAsset(assetPath, error, true);
        if (asset == nullptr) {
            return false;
        }
        for (auto& [handle, entry] : effects_) {
            (void)handle;
            if (entry.instance.assetPath != assetPath) {
                continue;
            }
            ::vfx::Effect* replacement =
                runtime_->reloadEffect(entry.effect, *asset, makeDesc(entry.instance), error);
            if (replacement == nullptr) {
                return false;
            }
            entry.effect = replacement;
            applyProperties(*entry.effect, entry.instance);
        }
        return true;
    }

  private:
    struct EffectEntry {
        ::vfx::Effect* effect = nullptr;
        VfxGpuInstance instance;
    };

    std::shared_ptr<const ::vfx::Asset> loadAsset(const std::string& path, std::string* error,
                                                  const bool force = false) {
        if (!force) {
            const auto it = assets_.find(path);
            if (it != assets_.end()) {
                return it->second;
            }
        }
        std::shared_ptr<const ::vfx::Asset> asset = runtime_->loadAsset(path, error);
        if (asset != nullptr) {
            assets_[path] = asset;
        }
        return asset;
    }

    ::vfx::EffectDesc makeDesc(const VfxGpuInstance& instance) const {
        ::vfx::EffectDesc desc;
        desc.transform = toVfxMatrix(instance.worldTransform);
        desc.playOnAwake = instance.enabled && instance.playOnAwake;
        desc.playRate = instance.playRate;
        desc.randomSeed = instance.randomSeed;
        return desc;
    }

    static void applyProperties(::vfx::Effect& effect, const VfxGpuInstance& instance) {
        for (const VfxGpuProperty& property : instance.properties) {
            (void)effect.setProperty(property.name, toVfxProperty(property));
        }
    }

    ::vfx::Effect* find(const std::uint64_t handle, std::string* error) {
        const auto it = effects_.find(handle);
        if (it == effects_.end()) {
            if (error != nullptr) {
                *error = "VFX ECS instance handle is not registered";
            }
            return nullptr;
        }
        return it->second.effect;
    }

    void render(const hbg::render::ExternalVfxPassContext& context) {
        if (runtime_ == nullptr || effects_.empty() || !context.depth.valid()) {
            return;
        }
        runtime_->update(context.deltaSeconds);
        ::vfx::FrameContext frame;
        frame.view = toVfxMatrix(context.view);
        frame.projection = toVfxMatrix(context.projection);
        frame.viewProjection = toVfxMatrix(context.viewProjection);
        frame.prevViewProjection = toVfxMatrix(context.prevViewProjection);
        frame.cameraPosition = toVfxVec3(context.cameraPosition);
        frame.cameraForward = toVfxVec3(context.cameraForward);
        frame.cameraRight = toVfxVec3(context.cameraRight);
        frame.cameraUp = toVfxVec3(context.cameraUp);
        frame.screenSize = ::vfx::Vec2{context.screenSize.x, context.screenSize.y};
        frame.time = context.time;
        frame.deltaTime = context.deltaSeconds;
        frame.frameIndex = context.frameIndex;
        frame.sceneDepth = backend_->importTexture(context.depth);
        frame.sceneColor = backend_->importTexture(context.color);
        backend_->begin(context.encoder, static_cast<bgfx::ViewId>(context.viewId));
        runtime_->encodeSimulation(*backend_, frame);
        runtime_->beginOutputFrame();
        runtime_->encodeOutput(*backend_, frame);
        backend_->end();
    }

    hbg::render::ForwardRenderer* renderer_ = nullptr;
    std::unique_ptr<hbg::vfxbridge::HbgVfxBackend> backend_;
    std::unique_ptr<::vfx::Runtime> runtime_;
    std::unordered_map<std::uint64_t, EffectEntry> effects_;
    std::unordered_map<std::string, std::shared_ptr<const ::vfx::Asset>> assets_;
    std::uint64_t nextHandle_ = 1;
};

} // namespace

std::unique_ptr<VfxGpuBackend> makeVfxGpuBackend(render::RenderDevice* device) {
    if (device == nullptr || device->forwardRenderer() == nullptr ||
        device->resources() == nullptr) {
        return nullptr;
    }
    return std::make_unique<EcsVfxGpuBackend>(*device->forwardRenderer(), *device->resources());
}

} // namespace hbn::vfx

#else

namespace hbn::vfx {

std::unique_ptr<VfxGpuBackend> makeVfxGpuBackend(render::RenderDevice* device) {
    (void)device;
    return nullptr;
}

} // namespace hbn::vfx

#endif
