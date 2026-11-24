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
#include <thread>

int main() {
    HBN_LOG_INFO("game") << "empty game smoke";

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

    std::this_thread::sleep_for(std::chrono::seconds(3));
    return 0;
}
