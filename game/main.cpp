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

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

int parseFrames(const char* value) {
    const int frames = std::atoi(value);
    return frames > 0 ? frames : 3;
}

} // namespace

int main(int argc, char** argv) {
    bool headless = true;
    bool realtime = false;
    int frames = 3;
    for (int index = 1; index < argc; ++index) {
        if (std::strcmp(argv[index], "--headless") == 0) {
            headless = true;
        } else if (std::strcmp(argv[index], "--window") == 0) {
            headless = false;
        } else if (std::strcmp(argv[index], "--realtime") == 0) {
            realtime = true;
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            frames = parseFrames(argv[index] + 9);
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return 2;
        }
    }

    HBN_LOG_INFO("game") << "starting empty game loop";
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
    return loop.run();
}