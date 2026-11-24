#ifndef HELLO_PLUGIN_TYPES_H
#define HELLO_PLUGIN_TYPES_H

#include <stdint.h>

typedef struct HelloSpin {
    float speed;
    float angle;
} HelloSpin;

static inline uint64_t hello_spin_type_id(void) {
    const char* text = "plugin.hello.Spin";
    uint64_t hash = 14695981039346656037ull;
    while (*text != '\0') {
        hash ^= (uint64_t)(unsigned char)*text++;
        hash *= 1099511628211ull;
    }
    return hash;
}

#define HELLO_ASSET_TYPE_NAME "HelloAsset"
#define HELLO_ASSET_TYPE_EXTENSION ".hello"

#endif
