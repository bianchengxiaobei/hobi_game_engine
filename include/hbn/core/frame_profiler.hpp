#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string_view>

namespace hbn::profile {

enum class ProfileCategory : std::uint8_t {
    Frame,
    World,
    Render,
    Asset,
    Script,
    Physics,
    Audio,
    UI,
    Editor,
    Debug
};

inline constexpr std::size_t kProfileMaxFrames = 300;
inline constexpr std::size_t kProfileMaxScopesPerFrame = 192;
inline constexpr std::size_t kProfileScopeNameBytes = 48;
inline constexpr std::uint16_t kInvalidProfileScopeIndex = 0xffff;

struct ProfileScopeSample {
    char name[kProfileScopeNameBytes] = {};
    float startMs = 0.0f;
    float endMs = -1.0f;
    ProfileCategory category = ProfileCategory::Frame;
    std::uint8_t depth = 0;
    bool incomplete = false;
};

struct FrameExternalStats {
    double gpuFrameMs = 0.0;
    std::uint32_t drawCalls = 0;
    std::uint32_t computeCalls = 0;
    std::uint64_t textureBytes = 0;
    std::uint64_t renderTargetBytes = 0;
    std::uint64_t processWorkingSetBytes = 0;
    std::uint64_t assetHandles = 0;
    std::uint64_t entityCount = 0;
};

struct ProfileFrame {
    std::uint64_t frameIndex = 0;
    double absoluteStartMs = 0.0;
    float cpuTotalMs = 0.0f;
    double gpuMs = 0.0;
    FrameExternalStats external;
    std::array<ProfileScopeSample, kProfileMaxScopesPerFrame> scopes{};
    std::uint16_t scopeCount = 0;
    std::uint16_t droppedScopes = 0;
};
struct ScopeToken {
    std::uint16_t index = kInvalidProfileScopeIndex;
    std::uint16_t parentDepth = 0;
    bool active = false;
};

class FrameProfiler {
  public:
    class FrameRange {
      public:
        class const_iterator {
          public:
            using iterator_category = std::forward_iterator_tag;
            using value_type = ProfileFrame;
            using difference_type = std::ptrdiff_t;
            using pointer = const ProfileFrame*;
            using reference = const ProfileFrame&;

            const_iterator() = default;

            reference operator*() const noexcept { return (*range_)[index_]; }
            pointer operator->() const noexcept { return &(*range_)[index_]; }
            const_iterator& operator++() noexcept {
                ++index_;
                return *this;
            }
            const_iterator operator++(int) noexcept {
                const_iterator copy = *this;
                ++*this;
                return copy;
            }
            friend bool operator==(const const_iterator& lhs, const const_iterator& rhs) noexcept {
                return lhs.range_ == rhs.range_ && lhs.index_ == rhs.index_;
            }

          private:
            friend class FrameRange;
            const_iterator(const FrameRange* range, std::size_t index) noexcept
                : range_(range), index_(index) {}

            const FrameRange* range_ = nullptr;
            std::size_t index_ = 0;
        };

        FrameRange() = default;

        std::size_t size() const noexcept { return count_; }
        bool empty() const noexcept { return count_ == 0; }
        const ProfileFrame& operator[](std::size_t index) const noexcept {
            return (*owner_)[(first_ + index) % kProfileMaxFrames];
        }
        const_iterator begin() const noexcept { return const_iterator(this, 0); }
        const_iterator end() const noexcept { return const_iterator(this, count_); }

      private:
        friend class FrameProfiler;
        FrameRange(const FrameProfiler* owner, std::size_t first, std::size_t count) noexcept
            : owner_(owner), first_(first), count_(count) {}

        const FrameProfiler* owner_ = nullptr;
        std::size_t first_ = 0;
        std::size_t count_ = 0;

        friend class const_iterator;
    };

    FrameProfiler();
    ~FrameProfiler();
    FrameProfiler(const FrameProfiler&) = delete;
    FrameProfiler& operator=(const FrameProfiler&) = delete;

    void beginFrame(std::uint64_t frameIndex) noexcept;
    void endFrame(const FrameExternalStats& stats = {}) noexcept;
    ScopeToken beginScope(std::string_view name, ProfileCategory category) noexcept;
    void endScope(ScopeToken token) noexcept;

    void setEnabled(bool enabled) noexcept;
    bool enabled() const noexcept;
    void clear() noexcept;

    FrameRange frames() const noexcept;

  private:
    const ProfileFrame& operator[](std::size_t slot) const noexcept { return frames_[slot]; }

    using Clock = std::chrono::steady_clock;

    double millisecondsSinceOrigin(Clock::time_point time) const noexcept;

    std::unique_ptr<ProfileFrame[]> frames_;
    Clock::time_point origin_{};
    Clock::time_point frameStart_{};
    std::size_t writeSlot_ = 0;
    std::size_t frameCount_ = 0;
    std::size_t currentSlot_ = 0;
    std::uint16_t currentDepth_ = 0;
    bool enabled_ = true;
    bool frameOpen_ = false;
};

class ScopedProfile {
  public:
    ScopedProfile(std::string_view name, ProfileCategory category) noexcept;
    ~ScopedProfile();
    ScopedProfile(const ScopedProfile&) = delete;
    ScopedProfile& operator=(const ScopedProfile&) = delete;

  private:
    FrameProfiler* profiler_ = nullptr;
    ScopeToken token_{};
};

void setActiveFrameProfiler(FrameProfiler* profiler) noexcept;
FrameProfiler* activeFrameProfiler() noexcept;

} // namespace hbn::profile

#define HBN_PROFILE_CONCAT_IMPL(lhs, rhs) lhs##rhs
#define HBN_PROFILE_CONCAT(lhs, rhs) HBN_PROFILE_CONCAT_IMPL(lhs, rhs)
#define HBN_PROFILE_SCOPE(name, category)                                                          \
    ::hbn::profile::ScopedProfile HBN_PROFILE_CONCAT(hbnProfileScope_, __LINE__)((name), (category))
