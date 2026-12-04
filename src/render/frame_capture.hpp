#pragma once

#include <hbn/render/render_device.hpp>

#include <cstdint>
#include <memory>
#include <string>

namespace hbn::render {

// Owns the optional RenderDoc API and the single/multi-frame capture state.
// Windows loads renderdoc.dll dynamically; other platforms report unavailable.
class FrameCapture {
  public:
    struct Hooks {
        void* context = nullptr;
        void (*start)(void* context) = nullptr;
        std::uint32_t (*end)(void* context) = nullptr;
    };

    FrameCapture();
    explicit FrameCapture(Hooks hooks);
    ~FrameCapture();

    FrameCapture(const FrameCapture&) = delete;
    FrameCapture& operator=(const FrameCapture&) = delete;

    bool available() const noexcept { return status_.available; }
    const GpuCaptureStatus& status() const noexcept { return status_; }

    // Requests capture of the next render() frame. Idempotent while pending.
    bool request(std::string* error = nullptr);
    // Starts an explicit multi-frame capture.
    bool begin(std::string* error = nullptr);
    // Ends an explicit multi-frame capture.
    bool end(std::string* error = nullptr);

    // Called by RenderDevice around each render() call. A requested single
    // frame starts and ends here; an explicit multi-frame capture is untouched.
    void beginFrame();
    void endFrame();
    void shutdown();

  private:
    struct RenderDoc;

    bool fail(std::string* error, std::string message);
    bool failUnavailable(std::string* error);
    void stopActive();

    std::unique_ptr<RenderDoc> renderDoc_;
    Hooks hooks_{};
    GpuCaptureStatus status_{};
    bool active_ = false;
    bool singleFrame_ = false;
    bool requested_ = false;
};

} // namespace hbn::render
