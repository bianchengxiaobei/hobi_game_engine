#include <hbn/plugin/abi.h>

#include "hello_component.h"

namespace {

struct HelloState {
    const HbnHostApiV1* api = nullptr;
    void* host = nullptr;
    HbnEntity entity = 0;
    HbnAsset asset = 0;
    uint64_t spinType = 0;
    bool initialized = false;
};

HelloState g_state;

void update(void* userData, float dt) {
    auto* state = static_cast<HelloState*>(userData);
    if (!state->initialized || state->api == nullptr || state->host == nullptr ||
        state->entity == 0 || state->spinType == 0) {
        return;
    }

    auto* spin = static_cast<HelloSpin*>(
        state->api->get_component(state->host, state->entity, state->spinType));
    if (spin != nullptr) {
        spin->angle += spin->speed * dt;
    }
}

int32_t attach(void* host, const HbnHostApiV1* api) {
    if (host == nullptr || api == nullptr || api->struct_size < sizeof(HbnHostApiV1) ||
        api->abi_version != HBN_HOST_API_VERSION || api->register_component_type == nullptr ||
        api->create_entity == nullptr || api->add_component == nullptr ||
        api->get_component == nullptr || api->register_system == nullptr ||
        api->register_asset_type == nullptr || api->load_asset == nullptr) {
        return 1;
    }

    g_state = HelloState{};
    g_state.api = api;
    g_state.host = host;

    const HbnComponentDesc componentDesc{
        sizeof(HbnComponentDesc),
        "HelloSpin",
        hello_spin_type_id(),
        sizeof(HelloSpin),
        alignof(HelloSpin),
        1,
        0,
    };
    g_state.spinType = api->register_component_type(host, &componentDesc);
    if (g_state.spinType == 0) {
        return 2;
    }

    const HbnAssetTypeDesc assetTypeDesc{sizeof(HbnAssetTypeDesc), HELLO_ASSET_TYPE_NAME,
                                         HELLO_ASSET_TYPE_EXTENSION};
    if (api->register_asset_type(host, &assetTypeDesc) == 0) {
        return 3;
    }

    g_state.asset = api->load_asset(host, "hello://spin/asset");
    if (g_state.asset == 0) {
        return 4;
    }

    g_state.entity = api->create_entity(host);
    if (g_state.entity == 0) {
        return 5;
    }

    const HelloSpin spin{1.0f, 0.0f};
    if (api->add_component(host, g_state.entity, g_state.spinType, &spin) != 0) {
        return 6;
    }

    const HbnSystemDesc systemDesc{
        sizeof(HbnSystemDesc), "HelloSpinSystem", 2, 0, &update, &g_state};
    api->register_system(host, &systemDesc);
    g_state.initialized = true;
    return 0;
}

void detach(void* host) {
    if (g_state.api != nullptr && g_state.asset != 0) {
        g_state.api->release_asset(g_state.host, g_state.asset);
    }
    if (g_state.api != nullptr && g_state.host != nullptr && g_state.entity != 0) {
        g_state.api->destroy_entity(g_state.host, g_state.entity);
    }
    g_state = HelloState{};
    (void)host;
}

const HbnPluginDescV1 g_desc{
    sizeof(HbnPluginDescV1), HBN_PLUGIN_ABI_VERSION, "hello", "0.1.0", nullptr, &attach, &detach,
};

} // namespace

extern "C" const HbnPluginDescV1* hbn_plugin_desc_v1(void) { return &g_desc; }
