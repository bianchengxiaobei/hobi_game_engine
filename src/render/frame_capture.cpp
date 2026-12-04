#include "frame_capture.hpp"

#include <hbn/platform/dynamic_library.hpp>

#include <memory>
#include <string>
#include <utility>

#if defined(_MSC_VER)
#define HBN_RENDERDOC_CC __cdecl
#else
#define HBN_RENDERDOC_CC
#endif

namespace hbn::render {
namespace {

constexpr int kRenderDocApiVersion1_0 = 10000;

using RenderDocDevicePointer = void*;
using RenderDocWindowHandle = void*;

typedef void(HBN_RENDERDOC_CC* RenderDocGetAPIVersion)(int*, int*, int*);
typedef void(HBN_RENDERDOC_CC* RenderDocStartFrameCapture)(RenderDocDevicePointer,
                                                           RenderDocWindowHandle);
typedef std::uint32_t(HBN_RENDERDOC_CC* RenderDocEndFrameCapture)(RenderDocDevicePointer,
                                                                  RenderDocWindowHandle);
typedef int(HBN_RENDERDOC_CC* RenderDocGetAPI)(int, void**);

// Prefix of RenderDoc's append-only RENDERDOC_API_1_x struct through
// EndFrameCapture. Unused entries keep the ABI layout without exposing the
// vendor header to the rest of the engine.
struct RenderDocApi {
    RenderDocGetAPIVersion getAPIVersion;
    void* setCaptureOptionU32;
    void* setCaptureOptionF32;
    void* getCaptureOptionU32;
    void* getCaptureOptionF32;
    void* setFocusToggleKeys;
    void* setCaptureKeys;
    void* getOverlayBits;
    void* maskOverlayBits;
    void* removeHooks;
    void* unloadCrashHandler;
    void* setCaptureFilePathTemplate;
    void* getCaptureFilePathTemplate;
    void* getNumCaptures;
    void* getCapture;
    void* triggerCapture;
    void* isTargetControlConnected;
    void* launchReplayUI;
    void* setActiveWindow;
    RenderDocStartFrameCapture startFrameCapture;
    void* isFrameCapturing;
    RenderDocEndFrameCapture endFrameCapture;
};

void startRenderDocCapture(void* context) {
    auto* api = static_cast<RenderDocApi*>(context);
    if (api != nullptr && api->startFrameCapture != nullptr) {
        api->startFrameCapture(nullptr, nullptr);
    }
}

std::uint32_t endRenderDocCapture(void* context) {
    auto* api = static_cast<RenderDocApi*>(context);
    if (api == nullptr || api->endFrameCapture == nullptr) {
        return 0;
    }
    return api->endFrameCapture(nullptr, nullptr);
}

} // namespace

struct FrameCapture::RenderDoc {
    std::unique_ptr<hbn::platform::IDynamicLibrary> library;
    RenderDocApi* api = nullptr;
};

FrameCapture::FrameCapture() {
    std::unique_ptr<hbn::platform::IDynamicLibrary> library = hbn::platform::createDynamicLibrary();
    if (library == nullptr) {
        status_.lastError = "dynamic library loading is unavailable";
        return;
    }

    std::string loadError;
    if (!library->load("renderdoc.dll", &loadError)) {
        status_.lastError = loadError.empty() ? "RenderDoc is not available"
                                              : "RenderDoc is not available: " + loadError;
        return;
    }

    const auto getApi = reinterpret_cast<RenderDocGetAPI>(library->symbol("RENDERDOC_GetAPI"));
    if (getApi == nullptr) {
        status_.lastError = "RenderDoc API entry point is missing";
        return;
    }

    void* apiPointer = nullptr;
    if (getApi(kRenderDocApiVersion1_0, &apiPointer) != 1 || apiPointer == nullptr) {
        status_.lastError = "RenderDoc API 1.0 is unavailable";
        return;
    }

    auto* api = static_cast<RenderDocApi*>(apiPointer);
    if (api->startFrameCapture == nullptr || api->endFrameCapture == nullptr) {
        status_.lastError = "RenderDoc capture API is incomplete";
        return;
    }
    if (api->getAPIVersion != nullptr) {
        int major = 0;
        int minor = 0;
        int patch = 0;
        api->getAPIVersion(&major, &minor, &patch);
        if (major != 1) {
            status_.lastError = "unsupported RenderDoc API version";
            return;
        }
    }

    auto renderDoc = std::make_unique<RenderDoc>();
    renderDoc->library = std::move(library);
    renderDoc->api = api;
    renderDoc_ = std::move(renderDoc);
    hooks_.context = api;
    hooks_.start = &startRenderDocCapture;
    hooks_.end = &endRenderDocCapture;
    status_.available = true;
    status_.lastError.clear();
}

FrameCapture::FrameCapture(const Hooks hooks) {
    if (hooks.start == nullptr || hooks.end == nullptr) {
        status_.lastError = "RenderDoc API is unavailable";
        return;
    }
    hooks_ = hooks;
    status_.available = true;
}

FrameCapture::~FrameCapture() { shutdown(); }

bool FrameCapture::fail(std::string* error, std::string message) {
    status_.lastError = message;
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool FrameCapture::failUnavailable(std::string* error) {
    return fail(error,
                status_.lastError.empty() ? "RenderDoc is not available" : status_.lastError);
}

bool FrameCapture::request(std::string* error) {
    if (!status_.available) {
        return failUnavailable(error);
    }
    if (active_) {
        return fail(error, "a GPU capture is already active");
    }
    if (!requested_) {
        requested_ = true;
        status_.lastError.clear();
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool FrameCapture::begin(std::string* error) {
    if (!status_.available) {
        return failUnavailable(error);
    }
    if (active_) {
        return fail(error, "a GPU capture is already active");
    }
    if (requested_) {
        return fail(error, "a single-frame GPU capture is already requested");
    }
    hooks_.start(hooks_.context);
    active_ = true;
    singleFrame_ = false;
    status_.capturing = true;
    status_.lastError.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool FrameCapture::end(std::string* error) {
    if (!active_ || singleFrame_) {
        return fail(error, "no multi-frame GPU capture is active");
    }
    const bool succeeded = hooks_.end(hooks_.context) != 0;
    active_ = false;
    status_.capturing = false;
    if (!succeeded) {
        return fail(error, "RenderDoc failed to end the GPU capture");
    }
    ++status_.captureCount;
    status_.lastError.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void FrameCapture::beginFrame() {
    if (!status_.available || active_ || !requested_) {
        return;
    }
    hooks_.start(hooks_.context);
    active_ = true;
    singleFrame_ = true;
    requested_ = false;
    status_.capturing = true;
    status_.lastError.clear();
}

void FrameCapture::endFrame() {
    if (!active_ || !singleFrame_) {
        return;
    }
    const bool succeeded = hooks_.end(hooks_.context) != 0;
    active_ = false;
    singleFrame_ = false;
    status_.capturing = false;
    if (succeeded) {
        ++status_.captureCount;
        status_.lastError.clear();
    } else {
        status_.lastError = "RenderDoc failed to end the GPU capture";
    }
}

void FrameCapture::stopActive() {
    if (!active_) {
        return;
    }
    const bool succeeded = hooks_.end != nullptr && hooks_.end(hooks_.context) != 0;
    active_ = false;
    singleFrame_ = false;
    requested_ = false;
    status_.capturing = false;
    if (succeeded) {
        ++status_.captureCount;
    } else {
        status_.lastError = "RenderDoc failed to end the GPU capture";
    }
}

void FrameCapture::shutdown() {
    requested_ = false;
    stopActive();
}

} // namespace hbn::render
