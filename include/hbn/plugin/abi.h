#ifndef HBN_PLUGIN_ABI_H
#define HBN_PLUGIN_ABI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HBN_PLUGIN_ABI_VERSION 1u
#define HBN_HOST_API_VERSION 1u

typedef uint64_t HbnEntity;
typedef uint64_t HbnAsset;

typedef struct HbnComponentDesc {
    uint32_t struct_size;
    const char* name;
    uint64_t type_id;
    uint32_t size;
    uint32_t alignment;
    uint32_t version;
    uint32_t flags;
} HbnComponentDesc;

typedef struct HbnAssetTypeDesc {
    uint32_t struct_size;
    const char* name;
    const char* extension;
} HbnAssetTypeDesc;

typedef void (*HbnSystemUpdateFn)(void* user_data, float dt);

typedef struct HbnSystemDesc {
    uint32_t struct_size;
    const char* name;
    int32_t phase;
    int32_t priority;
    HbnSystemUpdateFn update;
    void* user_data;
} HbnSystemDesc;

typedef struct HbnPluginDescV1 HbnPluginDescV1;
typedef struct HbnHostApiV1 HbnHostApiV1;

struct HbnHostApiV1 {
    uint32_t struct_size;
    uint32_t abi_version;

    uint64_t (*register_component_type)(void* host, const HbnComponentDesc* desc);
    HbnEntity (*create_entity)(void* host);
    void (*destroy_entity)(void* host, HbnEntity entity);
    void* (*get_component)(void* host, HbnEntity entity, uint64_t type_id);
    int32_t (*add_component)(void* host, HbnEntity entity, uint64_t type_id, const void* data);
    void (*remove_component)(void* host, HbnEntity entity, uint64_t type_id);

    void (*register_system)(void* host, const HbnSystemDesc* desc);
    void (*log)(int32_t level, const char* category, const char* msg);
    HbnAsset (*load_asset)(void* host, const char* guid);
    void (*release_asset)(void* host, HbnAsset asset);

    uint64_t (*register_asset_type)(void* host, const HbnAssetTypeDesc* desc);
};

struct HbnPluginDescV1 {
    uint32_t struct_size;
    uint32_t api_version;
    const char* name;
    const char* version;
    const char* const* dependencies;
    int32_t (*attach)(void* host, const HbnHostApiV1* api);
    void (*detach)(void* host);
};

const HbnPluginDescV1* hbn_plugin_desc_v1(void);

#ifdef __cplusplus
}
#endif

#endif
