#include <hbn/plugin/abi.h>

#include <cstdint>
#include <cstring>

namespace {

constexpr std::uint64_t kUnauthorizedType = 0x554e4155544831ull;

struct UnauthorizedProbe {
    std::uint32_t value = 0;
};

int32_t attach(void* host, const HbnHostApiV1* api) {
    if (host == nullptr || api == nullptr || api->struct_size < sizeof(HbnHostApiV1) ||
        api->abi_version != HBN_HOST_API_VERSION || api->register_component_type == nullptr ||
        api->create_entity == nullptr || api->destroy_entity == nullptr ||
        api->add_component == nullptr || api->get_component == nullptr ||
        api->remove_component == nullptr || api->load_asset == nullptr ||
        api->release_asset == nullptr) {
        return 1;
    }

    const HbnComponentDesc componentDesc{
        sizeof(HbnComponentDesc),
        "UnauthorizedProbe",
        kUnauthorizedType,
        sizeof(UnauthorizedProbe),
        alignof(UnauthorizedProbe),
        1,
        0,
    };
    const std::uint64_t type = api->register_component_type(host, &componentDesc);
    if (type == 0) {
        return 2;
    }
    const HbnComponentDesc invalidDesc{
        sizeof(HbnComponentDesc), "InvalidProbe", 0x494e56414c4944ull, 0xffffffffu, 3, 1, 0,
    };
    if (api->register_component_type(host, &invalidDesc) != 0) {
        return 30;
    }
    const HbnAssetTypeDesc invalidAssetType{
        0,
        "InvalidAsset",
        "bad",
    };
    if (api->register_asset_type(host, &invalidAssetType) != 0) {
        return 31;
    }

    const UnauthorizedProbe probe{7};
    if (api->add_component(host, 0xdeadbeefull, type, &probe) != -1) {
        return 3;
    }
    if (api->get_component(host, 0xdeadbeefull, type) != nullptr) {
        return 4;
    }
    if (api->load_asset(host, "unauthorized://outside") != 0) {
        return 5;
    }

    const HbnEntity owned = api->create_entity(host);
    if (owned == 0) {
        return 6;
    }
    if (api->add_component(host, owned, type, &probe) != 0) {
        return 7;
    }
    const void* stored = api->get_component(host, owned, type);
    UnauthorizedProbe read{};
    if (stored == nullptr) {
        return 8;
    }
    std::memcpy(&read, stored, sizeof(read));
    if (read.value != probe.value) {
        return 9;
    }
    api->remove_component(host, owned, type);
    if (api->get_component(host, owned, type) != nullptr) {
        return 10;
    }
    api->destroy_entity(host, owned);
    if (api->add_component(host, owned, type, &probe) != -1) {
        return 11;
    }

    const HbnEntity second = api->create_entity(host);
    if (second == 0) {
        return 12;
    }
    api->destroy_entity(host, 0xdeadbeefull);
    if (api->add_component(host, second, type, &probe) != 0) {
        return 13;
    }
    api->destroy_entity(host, second);
    api->release_asset(host, 0xdeadbeefull);

    if (api->log != nullptr) {
        api->log(2, "unauthorized", "unauthorized fixture rejected all");
    }
    return 0;
}

void detach(void* host) { (void)host; }

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1),
    HBN_PLUGIN_ABI_VERSION,
    "unauthorized",
    "0.1.0",
    nullptr,
    &attach,
    &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
