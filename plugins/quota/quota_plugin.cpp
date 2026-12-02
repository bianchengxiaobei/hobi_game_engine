#include <hbn/plugin/abi.h>

#include <cstdint>
#include <string>

namespace {

int32_t attach(void* host, const HbnHostApiV1* api) {
    if (host == nullptr || api == nullptr || api->create_entity == nullptr ||
        api->register_component_type == nullptr || api->register_asset_type == nullptr) {
        return 1;
    }
    for (int index = 0; index < 8; ++index) {
        const std::string name = "QuotaType" + std::to_string(index);
        const HbnComponentDesc desc{
            sizeof(HbnComponentDesc),
            name.c_str(),
            0x1000ull + static_cast<std::uint64_t>(index),
            sizeof(int),
            alignof(int),
            1,
            0,
        };
        if (api->register_component_type(host, &desc) == 0) {
            break;
        }
    }
    for (int index = 0; index < 8; ++index) {
        const std::string name = "quota.asset." + std::to_string(index);
        const HbnAssetTypeDesc desc{
            sizeof(HbnAssetTypeDesc),
            name.c_str(),
            ".quota",
        };
        if (api->register_asset_type(host, &desc) == 0) {
            break;
        }
    }
    for (int index = 0; index < 16; ++index) {
        const HbnEntity entity = api->create_entity(host);
        if (entity == 0) {
            break;
        }
        if (api->add_component != nullptr) {
            int value = index;
            (void)api->add_component(host, entity, 0x1000ull, &value);
        }
    }
    return 0;
}

void detach(void* host) { (void)host; }

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1), HBN_PLUGIN_ABI_VERSION, "quota", "0.1.0", nullptr, &attach, &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
