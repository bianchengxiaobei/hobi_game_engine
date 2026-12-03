#include <hbn/core/frame_profiler.hpp>

#include <algorithm>
#include <cstring>

namespace hbn::profile {
namespace {

FrameProfiler* g_activeFrameProfiler = nullptr;

} // namespace

FrameProfiler::FrameProfiler()
    : frames_(std::make_unique<ProfileFrame[]>(kProfileMaxFrames)), origin_(Clock::now()) {}

FrameProfiler::~FrameProfiler() {
    if (g_activeFrameProfiler == this) {
        g_activeFrameProfiler = nullptr;
    }
}

void FrameProfiler::beginFrame(std::uint64_t frameIndex) noexcept {
    if (!enabled_) {
        return;
    }
    if (frameOpen_) {
        endFrame();
    }

    currentSlot_ = writeSlot_;
    frames_[currentSlot_] = ProfileFrame{};
    frameStart_ = Clock::now();

    ProfileFrame& frame = frames_[currentSlot_];
    frame.frameIndex = frameIndex;
    frame.absoluteStartMs = millisecondsSinceOrigin(frameStart_);
    currentDepth_ = 0;
    frameOpen_ = true;
}

void FrameProfiler::endFrame(const FrameExternalStats& stats) noexcept {
    if (!frameOpen_) {
        return;
    }

    ProfileFrame& frame = frames_[currentSlot_];
    const double frameEndMs = millisecondsSinceOrigin(Clock::now());
    const float frameDurationMs = static_cast<float>(frameEndMs - frame.absoluteStartMs);
    frame.cpuTotalMs = frameDurationMs;
    frame.gpuMs = stats.gpuFrameMs;
    frame.external = stats;

    for (std::size_t index = 0; index < frame.scopeCount; ++index) {
        ProfileScopeSample& scope = frame.scopes[index];
        if (scope.endMs < 0.0f) {
            scope.endMs = frameDurationMs;
            scope.incomplete = true;
        }
    }

    currentDepth_ = 0;
    frameOpen_ = false;
    writeSlot_ = (currentSlot_ + 1) % kProfileMaxFrames;
    if (frameCount_ < kProfileMaxFrames) {
        ++frameCount_;
    }
}

ScopeToken FrameProfiler::beginScope(std::string_view name, ProfileCategory category) noexcept {
    if (!enabled_ || !frameOpen_) {
        return {};
    }

    ScopeToken token;
    token.active = true;
    token.parentDepth = currentDepth_;
    if (currentDepth_ != 0xffff) {
        ++currentDepth_;
    }

    ProfileFrame& frame = frames_[currentSlot_];
    if (frame.scopeCount >= kProfileMaxScopesPerFrame) {
        ++frame.droppedScopes;
        return token;
    }

    token.index = frame.scopeCount++;
    ProfileScopeSample& scope = frame.scopes[token.index];
    const std::size_t length = std::min(name.size(), kProfileScopeNameBytes - 1);
    if (length != 0) {
        std::memcpy(scope.name, name.data(), length);
    }
    scope.name[length] = '\0';
    scope.startMs = static_cast<float>(
        std::chrono::duration<double, std::milli>(Clock::now() - frameStart_).count());
    scope.category = category;
    scope.depth = static_cast<std::uint8_t>(std::min<std::uint16_t>(token.parentDepth, 255));
    return token;
}

void FrameProfiler::endScope(ScopeToken token) noexcept {
    if (!token.active || !enabled_ || !frameOpen_) {
        return;
    }

    ProfileFrame& frame = frames_[currentSlot_];
    if (token.index < frame.scopeCount) {
        ProfileScopeSample& scope = frame.scopes[token.index];
        if (scope.endMs < 0.0f) {
            scope.endMs = static_cast<float>(
                std::chrono::duration<double, std::milli>(Clock::now() - frameStart_).count());
        }
    }
    currentDepth_ = token.parentDepth;
}

void FrameProfiler::setEnabled(bool enabled) noexcept {
    if (enabled_ == enabled) {
        return;
    }
    enabled_ = enabled;
    if (!enabled) {
        frameOpen_ = false;
        currentDepth_ = 0;
    }
}

bool FrameProfiler::enabled() const noexcept { return enabled_; }

void FrameProfiler::clear() noexcept {
    for (std::size_t slot = 0; slot < kProfileMaxFrames; ++slot) {
        frames_[slot] = ProfileFrame{};
    }
    writeSlot_ = 0;
    frameCount_ = 0;
    currentSlot_ = 0;
    currentDepth_ = 0;
    frameOpen_ = false;
}

FrameProfiler::FrameRange FrameProfiler::frames() const noexcept {
    if (frameCount_ == 0) {
        return {};
    }
    const std::size_t first = (writeSlot_ + kProfileMaxFrames - frameCount_) % kProfileMaxFrames;
    return FrameRange(this, first, frameCount_);
}

double FrameProfiler::millisecondsSinceOrigin(Clock::time_point time) const noexcept {
    return std::chrono::duration<double, std::milli>(time - origin_).count();
}

ScopedProfile::ScopedProfile(std::string_view name, ProfileCategory category) noexcept
    : profiler_(activeFrameProfiler()) {
    if (profiler_ != nullptr) {
        token_ = profiler_->beginScope(name, category);
    }
}

ScopedProfile::~ScopedProfile() {
    if (profiler_ != nullptr) {
        profiler_->endScope(token_);
    }
}

void setActiveFrameProfiler(FrameProfiler* profiler) noexcept { g_activeFrameProfiler = profiler; }

FrameProfiler* activeFrameProfiler() noexcept { return g_activeFrameProfiler; }

} // namespace hbn::profile
