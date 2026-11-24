#include "asset_scene.hpp"

#include <hbn/app/frame_loop.hpp>
#include <hbn/core/log.hpp>

#if defined(HBN_LINK_SIBLING_MODULES)
#include <anim/skeleton/Skeleton.h>
#include <cinerig/cinerig.hpp>
#include <insys/control_path.h>
#include <parcel/assets/asset.hpp>
#include <parcel/core/guid.hpp>
#include <parcel/runtime/asset_system.hpp>
#include <parcel/scene/scene_data.hpp>
#include <parcel/serialize/format.hpp>
#include <timeline/Version.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>

namespace {

int parseFrames(const char* value) {
    const int frames = std::atoi(value);
    return frames > 0 ? frames : 3;
}

} // namespace

int main(int argc, char** argv) {
    bool headless = true;
    bool realtime = false;
    bool expectScene = false;
    int frames = 3;
    std::string assetRoot;
    std::string package = "hbn_sample";
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--headless") == 0) {
            headless = true;
        } else if (std::strcmp(argv[index], "--window") == 0) {
            headless = false;
        } else if (std::strcmp(argv[index], "--realtime") == 0) {
            realtime = true;
        } else if (std::strcmp(argv[index], "--expect-scene") == 0) {
            expectScene = true;
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            frames = parseFrames(argv[index] + 9);
        } else if (std::strncmp(argv[index], "--assets-root=", 14) == 0) {
            assetRoot = argv[index] + 14;
        } else if (std::strncmp(argv[index], "--package=", 10) == 0) {
            package = argv[index] + 10;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }
    if (expectScene && assetRoot.empty()) {
        std::fprintf(stderr, "--expect-scene requires --assets-root\n");
        return 2;
    }

    HBN_LOG_INFO("game") << "starting game loop";
#if defined(HBN_LINK_SIBLING_MODULES)
    const auto version = timeline::versionString();
    (void)version;
    (void)cinerig::versionString();

    anim::Skeleton skeleton;
    (void)skeleton.rootIndex();

    const auto path = insys::parse_path("Keyboard/space");
    (void)path;

    const auto guid = parcel::core::Guid128::FromHex("00000000000000000000000000000000");
    (void)guid;
    (void)parcel::serialize::CheckVersion(parcel::serialize::kAssetVersion,
                                          parcel::serialize::kAssetVersion, "asset");
    (void)parcel::scene::StandardComponentRegistry();

    parcel::assets::TypeRegistry assetTypes;
    (void)assetTypes.Find("missing");
    parcel::runtime::AssetSystem assets;
    (void)assets.IsInitialized();
#endif

    hbn::World world;
    hbn::app::FrameLoop loop(world);
    hbn::app::FrameLoopConfig config;
    config.headless = headless;
    config.realtime = realtime;
    config.maxFrames = frames;
    config.window.width = 640;
    config.window.height = 360;
    config.window.title = "hobi_new";

    std::string error;
    if (!loop.initialize(config, &error)) {
        std::fprintf(stderr, "game loop initialization failed: %s\n", error.c_str());
        return 1;
    }

    std::unique_ptr<hbn::game::AssetScene> assetScene;
    std::uint64_t assetSystem = 0;
    if (!assetRoot.empty()) {
        assetScene = std::make_unique<hbn::game::AssetScene>();
        if (!assetScene->initialize(assetRoot, package, &error)) {
            std::fprintf(stderr, "asset scene initialization failed: %s\n", error.c_str());
            loop.shutdown();
            return 3;
        }

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (assetScene->healthy() && !assetScene->ready() &&
               std::chrono::steady_clock::now() < deadline) {
            assetScene->update(2.0);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (!assetScene->healthy()) {
            std::fprintf(stderr, "asset scene failed: %s\n", assetScene->error().c_str());
            assetScene->shutdown();
            loop.shutdown();
            return 4;
        }
        if (!assetScene->ready()) {
            std::fprintf(stderr, "asset scene did not become ready before timeout\n");
            assetScene->shutdown();
            loop.shutdown();
            return 4;
        }

        assetSystem =
            world.scheduler().add(hbn::FramePhase::BeginFrame, "game.asset_scene", {}, 0,
                                  [&assetScene](hbn::World&, float) { assetScene->update(2.0); });
        HBN_LOG_INFO("game") << "asset scene ready: meshes=" << assetScene->meshCount()
                             << " materials=" << assetScene->materialCount()
                             << " images=" << assetScene->imageCount()
                             << " revision=" << assetScene->revision();
    }

    const bool sceneGood =
        !expectScene || (assetScene && assetScene->ready() && assetScene->meshCount() == 1 &&
                         assetScene->materialCount() == 1 && assetScene->imageCount() == 1 &&
                         assetScene->pendingCount() == 0);
    const int loopResult = loop.run();
    if (assetSystem != 0) {
        world.scheduler().remove(assetSystem);
    }
    if (assetScene) {
        assetScene->shutdown();
        if (!assetScene->leaks()) {
            std::fprintf(stderr, "asset scene leaked handles after shutdown\n");
            loop.shutdown();
            return 5;
        }
    }
    loop.shutdown();
    if (loopResult != 0) {
        return loopResult;
    }
    if (!sceneGood) {
        std::fprintf(stderr, "asset scene counts do not match the sample package\n");
        return 6;
    }
    return 0;
}
