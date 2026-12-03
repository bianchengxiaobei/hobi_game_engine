#include <doctest/doctest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

#include <hbn/core/frame_profiler.hpp>

namespace {

class ActiveProfilerGuard {
  public:
    explicit ActiveProfilerGuard(hbn::profile::FrameProfiler& profiler)
        : previous_(hbn::profile::activeFrameProfiler()) {
        hbn::profile::setActiveFrameProfiler(&profiler);
    }

    ~ActiveProfilerGuard() { hbn::profile::setActiveFrameProfiler(previous_); }

    ActiveProfilerGuard(const ActiveProfilerGuard&) = delete;
    ActiveProfilerGuard& operator=(const ActiveProfilerGuard&) = delete;

  private:
    hbn::profile::FrameProfiler* previous_;
};

} // namespace

TEST_CASE("frame profiler records nested scopes in order") {
    using namespace hbn::profile;

    FrameProfiler profiler;
    ActiveProfilerGuard active(profiler);

    profiler.beginFrame(7);
    {
        HBN_PROFILE_SCOPE("outer", ProfileCategory::World);
        { HBN_PROFILE_SCOPE("inner", ProfileCategory::Render); }
    }
    profiler.endFrame();

    const FrameProfiler::FrameRange frames = profiler.frames();
    REQUIRE(frames.size() == 1);
    const ProfileFrame& frame = frames[0];
    CHECK(frame.frameIndex == 7);
    REQUIRE(frame.scopeCount == 2);
    CHECK(frame.droppedScopes == 0);
    CHECK(std::string_view(frame.scopes[0].name) == "outer");
    CHECK(std::string_view(frame.scopes[1].name) == "inner");
    CHECK(frame.scopes[0].category == ProfileCategory::World);
    CHECK(frame.scopes[1].category == ProfileCategory::Render);
    CHECK(frame.scopes[0].depth == 0);
    CHECK(frame.scopes[1].depth == 1);
    CHECK_FALSE(frame.scopes[0].incomplete);
    CHECK_FALSE(frame.scopes[1].incomplete);
    CHECK(frame.scopes[0].startMs >= 0.0f);
    CHECK(frame.scopes[0].endMs >= frame.scopes[0].startMs);
    CHECK(frame.scopes[1].startMs >= frame.scopes[0].startMs);
    CHECK(frame.scopes[1].endMs <= frame.scopes[0].endMs);
    CHECK(frame.cpuTotalMs >= frame.scopes[0].endMs);
}

TEST_CASE("frame profiler overwrites the ring in chronological order") {
    using namespace hbn::profile;

    FrameProfiler profiler;
    for (std::uint64_t index = 0; index < kProfileMaxFrames + 5; ++index) {
        profiler.beginFrame(index);
        const ScopeToken token = profiler.beginScope("frame", ProfileCategory::Frame);
        profiler.endScope(token);
        profiler.endFrame();
    }

    const FrameProfiler::FrameRange frames = profiler.frames();
    REQUIRE(frames.size() == kProfileMaxFrames);
    CHECK(frames[0].frameIndex == 5);
    CHECK(frames[kProfileMaxFrames - 1].frameIndex == kProfileMaxFrames + 4);
    for (std::size_t index = 0; index < frames.size(); ++index) {
        CHECK(frames[index].frameIndex == index + 5);
    }

    double previousStartMs = -1.0;
    for (const ProfileFrame& frame : frames) {
        CHECK(frame.absoluteStartMs >= previousStartMs);
        previousStartMs = frame.absoluteStartMs;
    }
}

TEST_CASE("frame profiler counts dropped scopes without corrupting depth") {
    using namespace hbn::profile;

    FrameProfiler profiler;
    profiler.beginFrame(1);

    std::array<ScopeToken, kProfileMaxScopesPerFrame + 8> tokens{};
    for (ScopeToken& token : tokens) {
        token = profiler.beginScope("scope", ProfileCategory::Debug);
    }
    for (auto iterator = tokens.rbegin(); iterator != tokens.rend(); ++iterator) {
        profiler.endScope(*iterator);
    }
    profiler.endFrame();

    const FrameProfiler::FrameRange frames = profiler.frames();
    REQUIRE(frames.size() == 1);
    CHECK(frames[0].scopeCount == kProfileMaxScopesPerFrame);
    CHECK(frames[0].droppedScopes == 8);
    CHECK(std::string_view(frames[0].scopes[0].name) == "scope");

    profiler.beginFrame(2);
    const ScopeToken token = profiler.beginScope("after-overflow", ProfileCategory::Frame);
    profiler.endScope(token);
    profiler.endFrame();

    CHECK(profiler.frames()[1].scopes[0].depth == 0);
}

TEST_CASE("frame profiler closes unfinished scopes at end frame") {
    using namespace hbn::profile;

    FrameProfiler profiler;
    profiler.beginFrame(3);
    const ScopeToken token = profiler.beginScope("unfinished", ProfileCategory::UI);
    CHECK(token.active);
    profiler.endFrame();

    const FrameProfiler::FrameRange frames = profiler.frames();
    REQUIRE(frames.size() == 1);
    const ProfileFrame& frame = frames[0];
    REQUIRE(frame.scopeCount == 1);
    CHECK(frame.scopes[0].incomplete);
    CHECK(frame.scopes[0].endMs >= frame.scopes[0].startMs);
    CHECK(frame.scopes[0].endMs == doctest::Approx(frame.cpuTotalMs));
}

TEST_CASE("frame profiler disabled mode records nothing") {
    using namespace hbn::profile;

    FrameProfiler profiler;
    ActiveProfilerGuard active(profiler);
    profiler.setEnabled(false);

    profiler.beginFrame(1);
    const ScopeToken token = profiler.beginScope("hidden", ProfileCategory::World);
    CHECK_FALSE(token.active);
    profiler.endScope(token);
    profiler.endFrame();
    CHECK(profiler.frames().empty());

    profiler.setEnabled(true);
    profiler.beginFrame(2);
    const ScopeToken visible = profiler.beginScope("visible", ProfileCategory::World);
    profiler.endScope(visible);
    profiler.endFrame();

    const FrameProfiler::FrameRange frames = profiler.frames();
    REQUIRE(frames.size() == 1);
    CHECK(frames[0].frameIndex == 2);
    CHECK(frames[0].scopeCount == 1);

    profiler.beginFrame(3);
    const ScopeToken dropped = profiler.beginScope("dropped", ProfileCategory::World);
    profiler.endScope(dropped);
    profiler.setEnabled(false);
    profiler.endFrame();
    CHECK(profiler.frames().size() == 1);
}

TEST_CASE("frame profiler clear keeps the active profiler") {
    using namespace hbn::profile;

    FrameProfiler profiler;
    ActiveProfilerGuard active(profiler);

    profiler.beginFrame(1);
    const ScopeToken token = profiler.beginScope("scope", ProfileCategory::Frame);
    profiler.endScope(token);
    profiler.endFrame();
    REQUIRE_FALSE(profiler.frames().empty());

    profiler.clear();
    CHECK(profiler.frames().empty());
    CHECK(activeFrameProfiler() == &profiler);

    profiler.beginFrame(2);
    CHECK(profiler.frames().empty());
    const ScopeToken next = profiler.beginScope("next", ProfileCategory::Frame);
    profiler.endScope(next);
    profiler.endFrame();
    CHECK(profiler.frames().size() == 1);
}

TEST_CASE("frame profiler stores external stats and truncates names") {
    using namespace hbn::profile;

    FrameProfiler profiler;
    profiler.beginFrame(9);
    const std::string longName(90, 'x');
    const ScopeToken token = profiler.beginScope(longName, ProfileCategory::Physics);
    profiler.endScope(token);

    FrameExternalStats stats;
    stats.gpuFrameMs = 4.5;
    stats.drawCalls = 12;
    stats.computeCalls = 3;
    stats.textureBytes = 1024;
    stats.renderTargetBytes = 2048;
    stats.processWorkingSetBytes = 4096;
    stats.assetHandles = 7;
    stats.entityCount = 42;
    profiler.endFrame(stats);

    const FrameProfiler::FrameRange frames = profiler.frames();
    REQUIRE(frames.size() == 1);
    const ProfileFrame& frame = frames[0];
    REQUIRE(frame.scopeCount == 1);
    CHECK(std::strlen(frame.scopes[0].name) == kProfileScopeNameBytes - 1);
    CHECK(frame.scopes[0].category == ProfileCategory::Physics);
    CHECK(frame.gpuMs == doctest::Approx(stats.gpuFrameMs));
    CHECK(frame.external.drawCalls == stats.drawCalls);
    CHECK(frame.external.computeCalls == stats.computeCalls);
    CHECK(frame.external.textureBytes == stats.textureBytes);
    CHECK(frame.external.renderTargetBytes == stats.renderTargetBytes);
    CHECK(frame.external.processWorkingSetBytes == stats.processWorkingSetBytes);
    CHECK(frame.external.assetHandles == stats.assetHandles);
    CHECK(frame.external.entityCount == stats.entityCount);
}
