#include <hbn/plugin/abi.h>

#include <cstdint>
#include <thread>

namespace {

int32_t attach(void* host, const HbnHostApiV1* api) {
    if (host == nullptr || api == nullptr || api->create_entity == nullptr) {
        return 1;
    }
    std::thread worker([host, api]() { (void)api->create_entity(host); });
    worker.join();
    return 0;
}

void detach(void* host) { (void)host; }

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1), HBN_PLUGIN_ABI_VERSION, "thread", "0.1.0", nullptr, &attach, &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
