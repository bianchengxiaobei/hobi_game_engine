#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "frame_capture.hpp"

#include <doctest/doctest.h>

#include <cstdint>
#include <string>

namespace {

struct FakeRenderDoc {
    int starts = 0;
    int ends = 0;
    bool endSucceeds = true;
};

void fakeStart(void* context) { ++static_cast<FakeRenderDoc*>(context)->starts; }

std::uint32_t fakeEnd(void* context) {
    auto* state = static_cast<FakeRenderDoc*>(context);
    ++state->ends;
    return state->endSucceeds ? 1u : 0u;
}

hbn::render::FrameCapture::Hooks fakeHooks(FakeRenderDoc& state) {
    return hbn::render::FrameCapture::Hooks{&state, &fakeStart, &fakeEnd};
}

} // namespace

TEST_CASE("frame capture reports unavailable without an API") {
    hbn::render::FrameCapture capture(hbn::render::FrameCapture::Hooks{});
    CHECK_FALSE(capture.available());
    CHECK_FALSE(capture.status().available);
    CHECK_FALSE(capture.status().capturing);
    CHECK(capture.status().captureCount == 0);

    std::string error;
    CHECK_FALSE(capture.request(&error));
    CHECK_FALSE(error.empty());
    CHECK(error.find("RenderDoc") != std::string::npos);

    error.clear();
    CHECK_FALSE(capture.begin(&error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(capture.end(&error));
}

TEST_CASE("frame capture default construction exposes a coherent status") {
    hbn::render::FrameCapture capture;
    CHECK(capture.status().available == capture.available());
    if (!capture.available()) {
        CHECK_FALSE(capture.status().lastError.empty());
    }
}

TEST_CASE("frame capture captures the next rendered frame") {
    FakeRenderDoc state;
    hbn::render::FrameCapture capture(fakeHooks(state));
    REQUIRE(capture.available());

    std::string error;
    CHECK(capture.request(&error));
    CHECK(error.empty());
    CHECK(capture.request(&error));
    CHECK_FALSE(capture.status().capturing);
    CHECK(state.starts == 0);

    capture.beginFrame();
    CHECK(capture.status().capturing);
    CHECK(state.starts == 1);
    capture.endFrame();
    CHECK_FALSE(capture.status().capturing);
    CHECK(state.ends == 1);
    CHECK(capture.status().captureCount == 1);

    capture.endFrame();
    CHECK(state.ends == 1);
}

TEST_CASE("frame capture supports explicit multi-frame capture") {
    FakeRenderDoc state;
    hbn::render::FrameCapture capture(fakeHooks(state));
    REQUIRE(capture.available());

    std::string error;
    CHECK(capture.begin(&error));
    CHECK(capture.status().capturing);
    CHECK(state.starts == 1);

    capture.beginFrame();
    capture.endFrame();
    CHECK(state.starts == 1);
    CHECK(state.ends == 0);

    error.clear();
    CHECK_FALSE(capture.request(&error));
    CHECK(error.find("already active") != std::string::npos);

    error.clear();
    CHECK(capture.end(&error));
    CHECK_FALSE(capture.status().capturing);
    CHECK(state.ends == 1);
    CHECK(capture.status().captureCount == 1);
}

TEST_CASE("frame capture reports end failures and handles shutdown") {
    FakeRenderDoc state;
    state.endSucceeds = false;
    {
        hbn::render::FrameCapture capture(fakeHooks(state));
        REQUIRE(capture.available());
        std::string error;
        CHECK(capture.request(&error));
        capture.beginFrame();
        capture.endFrame();
        CHECK_FALSE(capture.status().capturing);
        CHECK(capture.status().captureCount == 0);
        CHECK(capture.status().lastError.find("end") != std::string::npos);

        error.clear();
        CHECK(capture.request(&error));
        capture.beginFrame();
    }
    CHECK(state.starts == 2);
    CHECK(state.ends == 2);

    FakeRenderDoc multiState;
    {
        hbn::render::FrameCapture capture(fakeHooks(multiState));
        REQUIRE(capture.begin());
        CHECK(capture.status().capturing);
    }
    CHECK(multiState.starts == 1);
    CHECK(multiState.ends == 1);
}

TEST_CASE("frame capture rejects begin while a single frame is requested") {
    FakeRenderDoc state;
    hbn::render::FrameCapture capture(fakeHooks(state));
    REQUIRE(capture.available());
    REQUIRE(capture.request());

    std::string error;
    CHECK_FALSE(capture.begin(&error));
    CHECK(error.find("single-frame") != std::string::npos);
    CHECK(state.starts == 0);

    capture.beginFrame();
    capture.endFrame();
    CHECK(capture.status().captureCount == 1);
}
