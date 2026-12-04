#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include <hbn/core/math.hpp>

namespace hbn {

class World;

}

namespace hbn::render {

struct DebugLine {
    Vec3 from{};
    Vec3 to{};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    bool depthTest = true;
};

class DebugDraw {
  public:
    using Clock = std::chrono::steady_clock;

    static constexpr std::size_t kMaxLineCount = 65536;

    DebugDraw();

    void line(const Vec3& from, const Vec3& to, const Vec4& color, float durationSeconds = 0.0f,
              bool depthTest = true);
    void ray(const Vec3& origin, const Vec3& direction, float length, const Vec4& color,
             float durationSeconds = 0.0f, bool depthTest = true);
    void box(const Mat4& transform, const Vec3& halfExtent, const Vec4& color,
             float durationSeconds = 0.0f, bool depthTest = true);
    void sphere(const Vec3& center, float radius, const Vec4& color, std::uint32_t segments = 16,
                float durationSeconds = 0.0f, bool depthTest = true);
    void clear();

    void setDepthTestEnabled(bool enabled) noexcept;
    bool depthTestEnabled() const noexcept;

    void beginFrame(Clock::time_point now);
    std::span<const DebugLine> lines() const noexcept;
    std::size_t lineCount() const noexcept;
    std::size_t droppedLineCount() const noexcept;

  private:
    struct Lifetime {
        Clock::time_point expiresAt{};
        bool oneFrame = true;
    };

    void append(const Vec3& from, const Vec3& to, const Vec4& color, float durationSeconds,
                bool depthTest);

    std::vector<DebugLine> lines_;
    std::vector<Lifetime> lifetimes_;
    Clock::time_point now_{};
    std::size_t droppedLineCount_ = 0;
    bool overflowWarned_ = false;
    bool depthTestEnabled_ = true;
};

void installDebugDraw(World& world);
DebugDraw* debugDraw(World& world) noexcept;

} // namespace hbn::render
