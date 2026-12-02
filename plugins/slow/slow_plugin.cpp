#include <hbn/plugin/abi.h>

#include <chrono>
#include <cstdint>
#include <thread>

namespace {

void slowSystem(void*, float) { std::this_thread::sleep_for(std::chrono::milliseconds(2)); }

int32_t attach(void* host, const HbnHostApiV1* api) {
    if (host == nullptr || api == nullptr || api->register_system == nullptr) {
        return 1;
    }
    const HbnSystemDesc system{
        sizeof(HbnSystemDesc), "slow.system", 0, 0, &slowSystem, nullptr,
    };
    api->register_system(host, &system);
    return 0;
}

void detach(void* host) { (void)host; }

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1), HBN_PLUGIN_ABI_VERSION, "slow", "0.1.0", nullptr, &attach, &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
