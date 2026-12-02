#include <hbn/plugin/abi.h>

#include <cstdint>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace {

void crashingSystem(void*, float) {
#if defined(_WIN32)
    RaiseException(0xE0000001u, EXCEPTION_NONCONTINUABLE, 0, nullptr);
#else
    throw 42;
#endif
}

int32_t attach(void* host, const HbnHostApiV1* api) {
    if (host == nullptr || api == nullptr || api->register_system == nullptr) {
        return 1;
    }
    const HbnSystemDesc system{
        sizeof(HbnSystemDesc), "seh.system", 0, 0, &crashingSystem, nullptr,
    };
    api->register_system(host, &system);
    return 0;
}

void detach(void* host) { (void)host; }

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1), HBN_PLUGIN_ABI_VERSION, "seh", "0.1.0", nullptr, &attach, &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
