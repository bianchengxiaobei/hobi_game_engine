#pragma once

#include <cstdint>

#include <hbn/core/module_manifest.hpp>

namespace hbn {

class World;

struct RenderService;
struct AssetService;
struct AudioService;
struct UiService;
struct InputService;
struct PlatformService;
struct DiagnosticsService;

struct ModuleDesc {
    const char* name = nullptr;
    std::uint32_t apiVersion = kModuleApiVersion;
    // Nullptr-terminated array of dependency names.
    const char* const* dependencies = nullptr;
    bool optional = false;
};

struct ModuleContext {
    World& world;
    RenderService* render = nullptr;
    AssetService* asset = nullptr;
    AudioService* audio = nullptr;
    UiService* ui = nullptr;
    InputService* input = nullptr;
    PlatformService* platform = nullptr;
    DiagnosticsService* diagnostics = nullptr;
};

class IModule {
  public:
    virtual ~IModule() = default;

    virtual const ModuleDesc& desc() const = 0;
    virtual bool attach(ModuleContext& context) = 0;
    virtual void detach(ModuleContext& context) = 0;
};

} // namespace hbn
