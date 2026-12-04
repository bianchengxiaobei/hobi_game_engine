#include "screenshot_compare.hpp"

#include <hbn/physics/physics.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/secondary/cloth_asset.hpp>
#include <hbn/secondary/soft_body.hpp>
#include <hbn/secondary/soft_body_system.hpp>
#include <hbn/session/runtime.hpp>
#include <hbn/world/world.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace {

struct Options {
    bool cloth = false;
    std::string screenshotPath;
    std::string goldenPath;
};

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument(argv[i]);
        if (argument == "--cloth") {
            options.cloth = true;
        } else if (argument.starts_with("--screenshot=")) {
            options.screenshotPath = std::string(argument.substr(13));
        } else if (argument.starts_with("--golden=")) {
            options.goldenPath = std::string(argument.substr(9));
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            return false;
        }
    }
    if (!options.goldenPath.empty() && options.screenshotPath.empty()) {
        std::fprintf(stderr, "--golden requires --screenshot\n");
        return false;
    }
    return true;
}

hbn::PersistentId makeCamera(hbn::World& world, const bool clothView) {
    return world.commands().create({}, [&world, clothView](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = clothView ? hbn::Vec3{1.1F, 0.25F, 3.0F} : hbn::Vec3{0.0F, 0.0F, 3.0F};
        if (clothView) {
            constexpr float kYaw = 0.34F;
            transform.rotation =
                hbn::Quat{0.0F, std::sin(kYaw * 0.5F), 0.0F, std::cos(kYaw * 0.5F)};
        }
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::Camera camera;
        camera.aspect = 16.0F / 9.0F;
        camera.clearColor = hbn::Vec4{0.02F, 0.02F, 0.08F, 1.0F};
        world.registry().emplace<hbn::Camera>(entity, camera);
    });
}

hbn::PersistentId makeDynamicState(hbn::World& world) {
    return world.commands().create({}, [&world](const entt::entity entity) {
        hbn::SoftBodyState state;
        state.valid = true;
        state.positions = {
            hbn::Vec3{-0.55F, -0.35F, 1.0F},
            hbn::Vec3{0.55F, -0.35F, 1.0F},
            hbn::Vec3{0.0F, 0.55F, 1.0F},
        };
        state.previousPositions = state.positions;
        state.normals = {
            hbn::Vec3{0.0F, 0.0F, 1.0F},
            hbn::Vec3{0.0F, 0.0F, 1.0F},
            hbn::Vec3{0.0F, 0.0F, 1.0F},
        };
        state.indices = {0, 1, 2};
        world.registry().emplace<hbn::SoftBodyState>(entity, std::move(state));
    });
}

hbn::asset::AssetGuid makeClothGuid() {
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x5c;
    guid.bytes[1] = 0x10;
    return guid;
}

hbn::secondary::SoftBodySource makeClothSource() {
    constexpr int kResolution = 7;
    hbn::secondary::SoftBodySource source;
    source.cloth.version = 1;
    source.cloth.sourceMesh = makeClothGuid();
    source.cloth.sourceHash = "secondary-session-cloth";
    source.cloth.contentHash = 0x5c10U;
    source.cloth.topologyHash = 0x7e57U;
    source.cloth.friction = 0.65F;
    source.cloth.iterations = 8;
    source.cloth.doubleSided = true;

    source.vertices.reserve(static_cast<std::size_t>(kResolution * kResolution));
    for (int row = 0; row < kResolution; ++row) {
        const float y = 0.7F - 1.4F * static_cast<float>(row) / static_cast<float>(kResolution - 1);
        for (int column = 0; column < kResolution; ++column) {
            const float x =
                -0.9F + 1.8F * static_cast<float>(column) / static_cast<float>(kResolution - 1);
            const float rowFraction = static_cast<float>(row) / static_cast<float>(kResolution - 1);
            const float z = 0.12F * std::sin(x * 5.0F) * (1.0F - rowFraction);
            source.vertices.push_back(hbn::Vec3{x, y, z});
        }
    }
    source.cloth.pinnedVertices = {3};
    for (int row = 0; row + 1 < kResolution; ++row) {
        for (int column = 0; column + 1 < kResolution; ++column) {
            const auto a = static_cast<std::uint32_t>(row * kResolution + column);
            const auto b = a + 1U;
            const auto c = a + static_cast<std::uint32_t>(kResolution);
            const auto d = c + 1U;
            source.indices.insert(source.indices.end(), {a, c, b, b, c, d});
        }
    }
    return source;
}

hbn::PersistentId makeCloth(hbn::World& world) {
    return world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = hbn::Vec3{0.0F, 0.9F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::SoftBody body;
        body.cloth = makeClothGuid();
        body.friction = 0.65F;
        body.iterations = 8;
        body.vertexRadius = 0.02F;
        body.doubleSided = true;
        world.registry().emplace<hbn::SoftBody>(entity, body);
    });
}

hbn::PersistentId makeGround(hbn::World& world) {
    return world.commands().create({}, [&world](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = hbn::Vec3{0.0F, -0.2F, 0.0F};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
        hbn::RigidBody body;
        body.motionType = hbn::MotionType::Static;
        world.registry().emplace<hbn::RigidBody>(entity, body);
        hbn::Collider collider;
        collider.size = hbn::Vec3{4.0F, 0.2F, 4.0F};
        world.registry().emplace<hbn::Collider>(entity, collider);

        hbn::SoftBodyState state;
        state.valid = true;
        state.positions = {
            hbn::Vec3{-3.0F, -0.09F, -3.0F},
            hbn::Vec3{-3.0F, -0.09F, 3.0F},
            hbn::Vec3{3.0F, -0.09F, 3.0F},
            hbn::Vec3{3.0F, -0.09F, -3.0F},
        };
        state.previousPositions = state.positions;
        state.normals.assign(4, hbn::Vec3{0.0F, 1.0F, 0.0F});
        state.indices = {0, 1, 2, 0, 2, 3};
        state.bounds = hbn::Bounds{hbn::Vec3{-3.0F, -0.09F, -3.0F}, hbn::Vec3{3.0F, -0.09F, 3.0F}};
        world.registry().emplace<hbn::SoftBodyState>(entity, std::move(state));
    });
}

bool simulateCloth(hbn::World& world, const hbn::PersistentId owner, std::string* error) {
    hbn::physics::PhysicsWorld physics;
    hbn::physics::PhysicsConfig config;
    config.workerThreads = 1;
    if (!physics.initialize(config, error)) {
        return false;
    }

    const hbn::secondary::SoftBodySource source = makeClothSource();
    hbn::secondary::SoftBodySystem system;
    system.setPhysics(&physics);
    system.setSourceProvider(
        [source](const hbn::asset::AssetGuid&, hbn::secondary::SoftBodySource& out, std::string*) {
            out = source;
            return true;
        });

    constexpr float kDelta = 1.0F / 60.0F;
    for (int step = 0; step < 150; ++step) {
        if (!system.update(world, kDelta, error) || !physics.step(world, kDelta, error)) {
            physics.shutdown();
            return false;
        }
    }
    if (!system.update(world, kDelta, error)) {
        physics.shutdown();
        return false;
    }

    const entt::entity entity = world.lookup(owner);
    const hbn::SoftBodyState* state =
        entity == entt::null ? nullptr : world.registry().try_get<hbn::SoftBodyState>(entity);
    const bool valid = state != nullptr && state->valid && state->positions.size() == 49;
    bool draped = false;
    if (valid) {
        draped = state->positions[3].y > 1.45F;
        for (const hbn::Vec3& position : state->positions) {
            draped = draped && position.y > -0.2F;
        }
        draped = draped && state->bounds.min.y < 0.05F;
    }
    if (!valid || !draped) {
        if (error != nullptr) {
            *error = "cloth scene did not produce a pinned, ground-colliding Jolt soft body";
        }
        physics.shutdown();
        return false;
    }
    physics.shutdown();
    return true;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        return 2;
    }

    hbn::session::RuntimeConfig config;
    config.headless = false;
    config.realtime = false;
    config.width = 320;
    config.height = 180;
    config.enablePhysics = true;
    config.enablePhysics2D = false;
    config.enableScripts = false;
    config.enableInput = false;
    config.enableRender = true;
    config.enableAnimation = false;
    config.enableSecondary = false;
    config.enableAudio = false;
    config.enableTimeline = false;
    config.enableUi = false;
    config.enableVfx = false;
    config.enableNav = false;
    config.enableAi = false;
    config.enableStreaming = false;
    config.enableVegetation = false;
    config.enablePlugins = false;
    config.enableLocalization = false;

    hbn::session::RuntimeSession session;
    std::string error;
    if (!session.initialize(config, &error)) {
        std::fprintf(stderr, "secondary session smoke: initialize failed (%s)\n", error.c_str());
        return 77;
    }

    hbn::World& world = session.world();
    makeCamera(world, options.cloth);
    hbn::PersistentId clothOwner;
    if (options.cloth) {
        clothOwner = makeCloth(world);
        makeGround(world);
    } else {
        makeDynamicState(world);
    }
    world.endFrame(0.0F);

    if (options.cloth && !simulateCloth(world, clothOwner, &error)) {
        std::fprintf(stderr, "secondary session smoke: cloth simulation failed (%s)\n",
                     error.c_str());
        session.shutdown();
        return 1;
    }

    bool stepped = true;
    for (int frame = 0; frame < 2; ++frame) {
        if (!session.step(1.0F / 60.0F, &error)) {
            std::fprintf(stderr, "secondary session smoke: step failed (%s)\n", error.c_str());
            stepped = false;
            break;
        }
    }

    bool screenshotMatched = true;
    if (stepped && !options.screenshotPath.empty()) {
        std::error_code removeError;
        std::filesystem::remove(options.screenshotPath, removeError);
        if (!session.screenshot(options.screenshotPath, &error)) {
            std::fprintf(stderr, "secondary session smoke: screenshot failed (%s)\n",
                         error.c_str());
            screenshotMatched = false;
        } else if (!options.goldenPath.empty()) {
            hbn::test::GoldenCompareOptions compareOptions;
            hbn::test::GoldenCompareResult compareResult;
            std::string compareError;
            if (!hbn::test::compareGoldenScreenshot(options.screenshotPath, options.goldenPath,
                                                    compareOptions, &compareResult,
                                                    &compareError)) {
                std::fprintf(stderr, "secondary session smoke: golden failed (%s)\n",
                             compareError.c_str());
                screenshotMatched = false;
            }
        }
    }

    const hbn::session::RuntimeStats stats = session.stats();
    std::printf("secondary session smoke: mode=%s meshes=%llu draws=%llu error=%s\n",
                options.cloth ? "cloth" : "state",
                static_cast<unsigned long long>(stats.secondaryMeshes),
                static_cast<unsigned long long>(stats.secondaryDrawCalls), stats.lastError.c_str());
    session.shutdown();

    if (!stepped || !screenshotMatched) {
        return 1;
    }
    const std::size_t expectedMeshes = options.cloth ? 2 : 1;
    return stats.secondaryMeshes >= expectedMeshes && stats.secondaryDrawCalls > 0 ? 0 : 1;
}
