#include <hbn/world/world.hpp>

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--smoke") != 0) {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return 2;
        }
    }

    hbn::World world;
    const hbn::PersistentId id = world.commands().create();
    if (!id.valid()) {
        std::fprintf(stderr, "min smoke: id allocation failed\n");
        return 3;
    }

    world.endFrame();
    const entt::entity entity = world.lookup(id);
    if (entity == entt::null || !world.registry().valid(entity)) {
        std::fprintf(stderr, "min smoke: entity was not created\n");
        return 4;
    }
    if (world.persistentId(entity) != id) {
        std::fprintf(stderr, "min smoke: persistent id mismatch\n");
        return 5;
    }

    world.commands().destroy(id);
    world.endFrame();
    if (world.lookup(id) != entt::null || world.registry().valid(entity)) {
        std::fprintf(stderr, "min smoke: entity was not destroyed\n");
        return 6;
    }

    std::puts("hbn_min smoke: ok");
    return 0;
}
