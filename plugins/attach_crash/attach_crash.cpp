#include <hbn/plugin/abi.h>

#include <cstdint>

namespace {

int32_t attach(void*, const HbnHostApiV1*) { throw 7; }

void detach(void* host) { (void)host; }

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1),
    HBN_PLUGIN_ABI_VERSION,
    "attach_crash",
    "0.1.0",
    nullptr,
    &attach,
    &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
