#include <hbn/plugin/abi.h>

#include <cstdint>

namespace {

struct DependentPod {
    int value = 0;
};

const char* const kDependencies[] = {"hello", nullptr};

std::uint64_t dependentTypeId() { return 0x9E3779B97F4A7C15ull; }

int32_t attach(void* host, const HbnHostApiV1* api) {
    if (host == nullptr || api == nullptr || api->register_component_type == nullptr) {
        return 1;
    }
    const HbnComponentDesc desc{
        sizeof(HbnComponentDesc),
        "DependentPod",
        dependentTypeId(),
        sizeof(DependentPod),
        alignof(DependentPod),
        1,
        0,
    };
    return api->register_component_type(host, &desc) == dependentTypeId() ? 0 : 2;
}

void detach(void* host) { (void)host; }

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1),
    HBN_PLUGIN_ABI_VERSION,
    "dep",
    "0.1.0",
    kDependencies,
    &attach,
    &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
