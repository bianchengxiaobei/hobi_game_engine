#include <hbn/render/lod_system.hpp>

#if defined(HBN_HAS_HBG)
#include <ecs/systems/lod.h>
#endif

namespace hbn::render {

void LODSystem::update(entt::registry& registry) noexcept {
#if defined(HBN_HAS_HBG)
    hbg::ecs::updateLODRanges(registry);
    hbg::ecs::updateLODGroupWorldReferencePoints(registry);
#else
    (void)registry;
#endif
}

} // namespace hbn::render
