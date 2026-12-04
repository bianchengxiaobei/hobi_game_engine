#include <hbn/render/debug_draw.hpp>

#include <algorithm>
#include <array>
#include <cmath>

#include <hbn/core/log.hpp>
#include <hbn/world/world.hpp>

namespace hbn::render {

DebugDraw::DebugDraw() : now_(Clock::now()) {
    lines_.reserve(1024);
    lifetimes_.reserve(1024);
}

void DebugDraw::line(const Vec3& from, const Vec3& to, const Vec4& color,
                     const float durationSeconds, const bool depthTest) {
    append(from, to, color, durationSeconds, depthTest);
}

void DebugDraw::ray(const Vec3& origin, const Vec3& direction, const float length,
                    const Vec4& color, const float durationSeconds, const bool depthTest) {
    const float lengthSquared =
        direction.x * direction.x + direction.y * direction.y + direction.z * direction.z;
    if (!(length > 0.0f) || !std::isfinite(length) || !std::isfinite(lengthSquared) ||
        !(lengthSquared > 1.0e-20f)) {
        return;
    }
    const float inverseLength = 1.0f / std::sqrt(lengthSquared);
    append(origin,
           Vec3{origin.x + direction.x * inverseLength * length,
                origin.y + direction.y * inverseLength * length,
                origin.z + direction.z * inverseLength * length},
           color, durationSeconds, depthTest);
}

void DebugDraw::box(const Mat4& transform, const Vec3& halfExtent, const Vec4& color,
                    const float durationSeconds, const bool depthTest) {
    std::array<Vec3, 8> corners{};
    for (std::uint32_t index = 0; index < static_cast<std::uint32_t>(corners.size()); ++index) {
        const float x = (index & 1U) != 0 ? halfExtent.x : -halfExtent.x;
        const float y = (index & 2U) != 0 ? halfExtent.y : -halfExtent.y;
        const float z = (index & 4U) != 0 ? halfExtent.z : -halfExtent.z;
        corners[index] = transformPoint(transform, Vec3{x, y, z});
    }

    constexpr std::array<std::array<std::uint32_t, 2>, 12> edges{{
        {0, 1},
        {2, 3},
        {4, 5},
        {6, 7},
        {0, 2},
        {1, 3},
        {4, 6},
        {5, 7},
        {0, 4},
        {1, 5},
        {2, 6},
        {3, 7},
    }};
    for (const std::array<std::uint32_t, 2>& edge : edges) {
        append(corners[edge[0]], corners[edge[1]], color, durationSeconds, depthTest);
    }
}

void DebugDraw::sphere(const Vec3& center, const float radius, const Vec4& color,
                       const std::uint32_t segments, const float durationSeconds,
                       const bool depthTest) {
    if (!(radius > 0.0f) || !std::isfinite(radius) || segments < 3) {
        return;
    }
    constexpr float kTwoPi = 6.28318530717958647692f;
    const float step = kTwoPi / static_cast<float>(segments);
    for (std::uint32_t index = 0; index < segments; ++index) {
        const float angle = step * static_cast<float>(index);
        const float nextAngle = step * static_cast<float>(index + 1);
        const float cosine = std::cos(angle);
        const float sine = std::sin(angle);
        const float nextCosine = std::cos(nextAngle);
        const float nextSine = std::sin(nextAngle);
        const float x0 = center.x + cosine * radius;
        const float y0 = center.y + sine * radius;
        const float y1 = center.y + nextSine * radius;
        const float x1 = center.x + nextCosine * radius;
        const float z0 = center.z + sine * radius;
        const float z1 = center.z + nextSine * radius;
        const float y2 = center.y + cosine * radius;
        const float y3 = center.y + nextCosine * radius;
        append(Vec3{x0, y0, center.z}, Vec3{x1, y1, center.z}, color, durationSeconds, depthTest);
        append(Vec3{x0, center.y, z0}, Vec3{x1, center.y, z1}, color, durationSeconds, depthTest);
        append(Vec3{center.x, y2, z0}, Vec3{center.x, y3, z1}, color, durationSeconds, depthTest);
    }
}

void DebugDraw::clear() {
    lines_.clear();
    lifetimes_.clear();
    droppedLineCount_ = 0;
    overflowWarned_ = false;
}

void DebugDraw::setDepthTestEnabled(const bool enabled) noexcept { depthTestEnabled_ = enabled; }

bool DebugDraw::depthTestEnabled() const noexcept { return depthTestEnabled_; }

void DebugDraw::beginFrame(const Clock::time_point now) {
    std::size_t writeIndex = 0;
    for (std::size_t readIndex = 0; readIndex < lines_.size(); ++readIndex) {
        const Lifetime& lifetime = lifetimes_[readIndex];
        if (lifetime.oneFrame || lifetime.expiresAt <= now) {
            continue;
        }
        if (writeIndex != readIndex) {
            lines_[writeIndex] = lines_[readIndex];
            lifetimes_[writeIndex] = lifetime;
        }
        ++writeIndex;
    }
    lines_.resize(writeIndex);
    lifetimes_.resize(writeIndex);
    now_ = now;
}

std::span<const DebugLine> DebugDraw::lines() const noexcept {
    return std::span<const DebugLine>(lines_.data(), lines_.size());
}

std::size_t DebugDraw::lineCount() const noexcept { return lines_.size(); }

std::size_t DebugDraw::droppedLineCount() const noexcept { return droppedLineCount_; }

void DebugDraw::append(const Vec3& from, const Vec3& to, const Vec4& color,
                       const float durationSeconds, const bool depthTest) {
    if (lines_.size() >= kMaxLineCount) {
        ++droppedLineCount_;
        if (!overflowWarned_) {
            overflowWarned_ = true;
            HBN_LOG_WARN("render") << "DebugDraw line limit reached (" << kMaxLineCount
                                   << "); additional segments dropped";
        }
        return;
    }

    const bool persistent = durationSeconds > 0.0f && std::isfinite(durationSeconds);
    DebugLine line;
    line.from = from;
    line.to = to;
    line.color = color;
    line.depthTest = depthTest && depthTestEnabled_;
    Lifetime lifetime;
    lifetime.oneFrame = !persistent;
    if (persistent) {
        lifetime.expiresAt = now_ + std::chrono::duration_cast<Clock::duration>(
                                        std::chrono::duration<double>(durationSeconds));
    }
    lines_.push_back(line);
    lifetimes_.push_back(lifetime);
}

void installDebugDraw(World& world) {
    entt::registry& registry = world.registry();
    if (registry.ctx().find<DebugDraw>() == nullptr) {
        registry.ctx().emplace<DebugDraw>();
    }
}

DebugDraw* debugDraw(World& world) noexcept { return world.registry().ctx().find<DebugDraw>(); }

} // namespace hbn::render
