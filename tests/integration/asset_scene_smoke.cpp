#include "asset_scene.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

namespace {

struct Options {
    std::string assetsRoot;
    std::string package = "hbn_sample";
    std::string scene = "scenes/humanoid.hbnscene";
    std::string sceneAsset;
    int frames = 60;
};

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--assets-root=", 14) == 0) {
            options.assetsRoot = argv[index] + 14;
        } else if (std::strncmp(argv[index], "--package=", 10) == 0) {
            options.package = argv[index] + 10;
        } else if (std::strncmp(argv[index], "--scene=", 8) == 0) {
            options.scene = argv[index] + 8;
        } else if (std::strncmp(argv[index], "--scene-asset=", 14) == 0) {
            options.sceneAsset = argv[index] + 14;
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            options.frames = std::atoi(argv[index] + 9);
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return false;
        }
    }
    return !options.assetsRoot.empty() && options.frames > 0;
}

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::fprintf(stderr, "usage: hbn_asset_scene_smoke --assets-root=<dir> "
                             "[--package=hbn_sample] [--scene=scenes/humanoid.hbnscene] "
                             "[--scene-asset=<address>] [--frames=60]\n");
        return 2;
    }
    hbn::game::AssetScene scene;
    std::string error;
    if (!scene.initialize(options.assetsRoot, options.package, &error, true)) {
        std::fprintf(stderr, "asset scene initialize failed: %s\n", error.c_str());
        return 3;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (scene.healthy() && !scene.ready() && std::chrono::steady_clock::now() < deadline) {
        scene.update(2.0);
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    if (!scene.healthy() || !scene.ready()) {
        std::fprintf(stderr, "asset scene not ready: %s\n", scene.error().c_str());
        scene.shutdown();
        return 4;
    }
    const bool sceneAssetMode = !options.sceneAsset.empty();
    if (sceneAssetMode) {
        if (!scene.initializeSceneAsset(options.sceneAsset, &error)) {
            std::fprintf(stderr, "asset scene asset load failed: %s\n", error.c_str());
            scene.shutdown();
            return 5;
        }
    } else if (!scene.initializeScene(options.scene, &error)) {
        std::fprintf(stderr, "asset scene load failed: %s\n", error.c_str());
        scene.shutdown();
        return 5;
    }

    for (int frame = 0; frame < options.frames; ++frame) {
        scene.update(2.0);
        if (!scene.updateVfx(1.0F / 60.0F, &error)) {
            std::fprintf(stderr, "asset scene update failed: %s\n", error.c_str());
            scene.shutdown();
            return 6;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    const std::size_t samples = scene.animationSamples();
    std::printf("asset scene smoke: meshes=%zu materials=%zu images=%zu objects=%zu "
                "resolved=%zu samples=%zu animators=%zu\n",
                scene.meshCount(), scene.materialCount(), scene.imageCount(),
                scene.renderObjectCount(), scene.sceneResolvedObjects(), samples,
                scene.animationAnimators());
    const bool ok =
        sceneAssetMode
            ? scene.meshCount() > 0 && scene.materialCount() > 0 && scene.renderObjectCount() > 0 &&
                  scene.sceneResolvedObjects() > 0 && scene.pendingCount() == 0
            : scene.meshCount() == 1 && scene.materialCount() == 1 && scene.imageCount() == 3 &&
                  scene.renderObjectCount() == 1 && scene.sceneResolvedObjects() == 1 &&
                  samples > 0 && scene.animationAnimators() == 1 && scene.pendingCount() == 0;
    scene.shutdown();
    if (!ok) {
        std::fprintf(stderr, "asset scene smoke assertions failed\n");
        return 7;
    }
    return 0;
}