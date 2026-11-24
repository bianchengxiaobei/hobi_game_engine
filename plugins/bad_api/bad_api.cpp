#include <hbn/plugin/abi.h>

namespace {

int32_t attach(void*, const HbnHostApiV1*) { return 1; }

void detach(void*) {}

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1),
    HBN_PLUGIN_ABI_VERSION + 1,
    "bad_api",
    "0.1.0",
    nullptr,
    &attach,
    &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
