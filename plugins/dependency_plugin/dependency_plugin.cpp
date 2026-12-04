#include <hbn/plugin/abi.h>

#include <cstdint>

#if defined(_WIN32)
extern "C" __declspec(dllimport) int hbn_sandbox_dependency_value();
#else
extern "C" int hbn_sandbox_dependency_value();
#endif

namespace {

int32_t attach(void* host, const HbnHostApiV1* api) {
    if (host == nullptr || api == nullptr || api->log == nullptr) {
        return 1;
    }
    if (hbn_sandbox_dependency_value() != 37) {
        return 2;
    }
    api->log(2, "dependency", "dependency plugin attached");
    return 0;
}

void detach(void* host) { (void)host; }

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1),
    HBN_PLUGIN_ABI_VERSION,
    "dependency_plugin",
    "0.1.0",
    nullptr,
    &attach,
    &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
