#include <hbn/render/render_submit.hpp>

#include <hbn/render/ecs_bridge.hpp>
#include <hbn/world/world.hpp>

namespace hbn::render {
namespace {

bool fail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

} // namespace

RenderSubmitSystem::RenderSubmitSystem(RenderDevice& device, EcsBridge& bridge) noexcept
    : device_(&device), bridge_(&bridge) {}

void RenderSubmitSystem::setCameraCullingMask(const std::uint32_t mask) noexcept {
    if (bridge_ != nullptr) {
        bridge_->setCameraCullingMask(mask);
    }
}

bool RenderSubmitSystem::submit(World& world, const hbg::render::RenderScene& scene,
                                const std::uint16_t width, const std::uint16_t height,
                                const float time, std::string* error) {
    if (device_ == nullptr || bridge_ == nullptr || !device_->initialized()) {
        return fail(error, "render submit system is not initialized");
    }

#if defined(HBN_HAS_HDRP) && !defined(HBN_HAS_HBG)
    (void)world;
    (void)scene_;
    return device_->render(scene, width, height, time, error);
#else
    if (scene_ != &scene) {
        bridge_->setRenderScene(&scene);
        scene_ = &scene;
    }
    if (!bridge_->update(world, error)) {
        if (error != nullptr && error->empty()) {
            *error = "render ECS bridge update failed";
        }
        return false;
    }

    const hbg::render::EcsDrawSource* source = bridge_->drawSource();
    if (source == nullptr) {
        return fail(error, "render ECS bridge did not expose a draw source");
    }

    device_->setDrawSource(source);
    return device_->render(scene, width, height, time, error);
#endif
}

const RenderFrameStats& RenderSubmitSystem::stats() const noexcept {
    static const RenderFrameStats kEmpty;
    return device_ != nullptr ? device_->lastFrameStats() : kEmpty;
}

} // namespace hbn::render
