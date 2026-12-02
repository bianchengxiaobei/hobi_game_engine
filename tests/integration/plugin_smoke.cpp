#include <hbn/plugin/plugin_library_cache.hpp>
#include <hbn/plugin/plugin_manager.hpp>

#include <cstdio>

#include <hbn/world/world.hpp>

int main() {
    hbn::World world;
    hbn::plugin::PluginManager manager(world);

    for (int cycle = 0; cycle < 3; ++cycle) {
        const auto loaded = manager.load(HBN_HELLO_PLUGIN);
        if (!loaded) {
            std::fprintf(stderr, "plugin load failed: %s\n", loaded.error().c_str());
            return 1;
        }
        world.endFrame();
        const auto statuses = manager.statuses();
        if (statuses.size() != 1 || statuses[0].state != hbn::plugin::PluginState::Active ||
            statuses[0].stats.entities != 1 || statuses[0].stats.systems != 1) {
            std::fprintf(stderr, "plugin status is wrong after load\n");
            return 2;
        }
        world.runFrame(1.0F / 60.0F);
        if (!manager.requestUnload("hello")) {
            std::fprintf(stderr, "plugin unload request was rejected\n");
            return 3;
        }
        manager.beginFrame();
        const auto unloadedStatuses = manager.statuses();
        if (unloadedStatuses.size() != 1 ||
            unloadedStatuses[0].state != hbn::plugin::PluginState::Unloaded) {
            std::fprintf(stderr, "plugin did not unload\n");
            return 4;
        }
        if (world.scheduler().size() != 0) {
            std::fprintf(stderr, "plugin systems were not released\n");
            return 5;
        }
    }

    manager.shutdown(false);
    hbn::plugin::PluginLibraryCache::instance().clear();
    std::puts("plugin smoke: ok");
    return 0;
}
