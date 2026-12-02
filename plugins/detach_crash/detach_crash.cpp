#include <hbn/plugin/abi.h>

#include <cstdint>

namespace {

struct LeakPod {
    int value = 0;
};

int32_t attach(void* host, const HbnHostApiV1* api) {
    if (host == nullptr || api == nullptr || api->register_component_type == nullptr ||
        api->create_entity == nullptr || api->add_component == nullptr) {
        return 1;
    }
    const HbnComponentDesc desc{
        sizeof(HbnComponentDesc), "LeakPod", 0x4C45414Bull, sizeof(LeakPod), alignof(LeakPod), 1, 0,
    };
    const std::uint64_t typeId = api->register_component_type(host, &desc);
    if (typeId == 0) {
        return 2;
    }
    const HbnEntity entity = api->create_entity(host);
    if (entity == 0) {
        return 3;
    }
    LeakPod value{17};
    return api->add_component(host, entity, typeId, &value) == 0 ? 0 : 4;
}

void detach(void* host) {
    (void)host;
    throw 9;
}

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1),
    HBN_PLUGIN_ABI_VERSION,
    "detach_crash",
    "0.1.0",
    nullptr,
    &attach,
    &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
