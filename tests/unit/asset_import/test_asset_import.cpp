#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <string_view>

#include <hbn/asset_import/asset_import.hpp>

namespace {

using hbn::asset_import::Backend;
using hbn::asset_import::Capabilities;
using hbn::asset_import::ModuleInfo;

} // namespace

TEST_CASE("asset import exposes the AIP-010 skeleton contract") {
    static_assert(hbn::asset_import::kApiVersion == 1u);

    const ModuleInfo info = hbn::asset_import::moduleInfo();
    CHECK(info.apiVersion == hbn::asset_import::kApiVersion);
    CHECK((info.backend == Backend::Stub || info.backend == Backend::Parcel));

    CHECK(hbn::asset_import::backendName(Backend::Stub) == std::string_view("stub"));
    CHECK(hbn::asset_import::backendName(Backend::Parcel) == std::string_view("parcel"));

    const Capabilities caps = hbn::asset_import::capabilities();
    CHECK(caps.parcel == (info.backend == Backend::Parcel));
    CHECK(caps.sourceScan == caps.parcel);
    CHECK(caps.sourceImport == caps.parcel);
    CHECK(caps.importRules == caps.parcel);
    CHECK(caps.dependencyGraph == caps.parcel);
    CHECK(caps.pack == caps.parcel);
    CHECK(caps.packVerify == caps.parcel);
    CHECK(caps.assetSync == caps.parcel);
    CHECK(caps.assetCatalog == caps.parcel);
}
