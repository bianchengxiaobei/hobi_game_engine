#include <hbn/asset_import/asset_import.hpp>

namespace hbn::asset_import {
namespace {

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
constexpr Backend kBackend = Backend::Parcel;
#else
constexpr Backend kBackend = Backend::Stub;
#endif

} // namespace

ModuleInfo moduleInfo() noexcept { return {kApiVersion, kBackend}; }

Capabilities capabilities() noexcept {
    Capabilities result;
    result.parcel = kBackend == Backend::Parcel;
    result.sourceScan = kBackend == Backend::Parcel;
    result.sourceImport = kBackend == Backend::Parcel;
    result.importRules = kBackend == Backend::Parcel;
    result.dependencyGraph = kBackend == Backend::Parcel;
    result.pack = kBackend == Backend::Parcel;
    result.packVerify = kBackend == Backend::Parcel;
    result.assetSync = kBackend == Backend::Parcel;
    result.assetCatalog = kBackend == Backend::Parcel;
    return result;
}

std::string_view backendName(const Backend backend) noexcept {
    switch (backend) {
    case Backend::Stub:
        return "stub";
    case Backend::Parcel:
        return "parcel";
    }
    return "unknown";
}

} // namespace hbn::asset_import
