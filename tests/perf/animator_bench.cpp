#include <hbn/scene/animator.hpp>
#include <hbn/scene/components.hpp>
#include <hbn/world/skin.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(HBN_HAS_ANIM)
#include <anim/clip/Clip.h>
#include <anim/clip/ClipIO.h>
#endif

namespace {

constexpr int kUnavailable = 77;

struct Options {
    std::uint32_t instances = 1000;
    std::uint32_t bones = 8;
    std::uint32_t frames = 60;
    std::uint32_t warmup = 10;
    double budgetMs = 2.0;
};

bool parseU32(const char* text, std::uint32_t& value) {
    char* end = nullptr;
    errno = 0;
    const unsigned long parsed = std::strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || parsed == 0 || parsed > UINT32_MAX) {
        return false;
    }
    value = static_cast<std::uint32_t>(parsed);
    return true;
}

bool parseOptions(const int argc, char** argv, Options& options) {
    for (int index = 1; index < argc; ++index) {
        if (std::strncmp(argv[index], "--instances=", 12) == 0) {
            if (!parseU32(argv[index] + 12, options.instances)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--bones=", 8) == 0) {
            if (!parseU32(argv[index] + 8, options.bones)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            if (!parseU32(argv[index] + 9, options.frames)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--warmup=", 9) == 0) {
            char* end = nullptr;
            const unsigned long parsed = std::strtoul(argv[index] + 9, &end, 10);
            if (end == argv[index] + 9 || *end != '\0' || parsed > UINT32_MAX) {
                return false;
            }
            options.warmup = static_cast<std::uint32_t>(parsed);
        } else if (std::strncmp(argv[index], "--budget-ms=", 12) == 0) {
            char* end = nullptr;
            const double parsed = std::strtod(argv[index] + 12, &end);
            if (end == argv[index] + 12 || *end != '\0' || !std::isfinite(parsed) ||
                parsed <= 0.0) {
                return false;
            }
            options.budgetMs = parsed;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return false;
        }
    }
    return true;
}

#if defined(HBN_HAS_ANIM)
std::vector<std::uint8_t> encodeBenchClip(const std::uint32_t bones) {
    anim::BoneLocalClip clip;
    clip.length = 1.0f;
    clip.looping = true;
    clip.channels.reserve(bones);
    for (std::uint32_t bone = 0; bone < bones; ++bone) {
        anim::BoneChannel channel;
        channel.boneIndex = static_cast<std::int32_t>(bone);
        channel.hasPosition = 1;
        const float x = 0.25f + static_cast<float>(bone) * 0.05f;
        channel.position[0].keys = {
            anim::Keyframe{0.0f, x, 0.0f, 0.0f},
            anim::Keyframe{1.0f, x + 0.1f, 0.0f, 0.0f},
        };
        clip.channels.push_back(std::move(channel));
    }
    return anim::encodeClip(clip);
}
#endif

#if defined(HBN_HAS_ANIM)
hbn::PersistentId createJoint(hbn::World& world, const hbn::PersistentId parent,
                              const std::uint32_t bone) {
    return world.commands().create(parent, [&world, bone](const entt::entity entity) {
        hbn::LocalTransform transform;
        transform.position = hbn::Vec3{static_cast<float>(bone) * 0.1f, 0.0f, 0.0f};
        world.registry().emplace<hbn::LocalTransform>(entity, transform);
    });
}

bool buildWorld(hbn::World& world, const std::uint32_t instances, const std::uint32_t bones,
                const hbn::asset::AssetGuid& guid, std::string& error) {
    for (std::uint32_t instance = 0; instance < instances; ++instance) {
        std::vector<hbn::PersistentId> joints;
        joints.reserve(bones);
        hbn::PersistentId parent{};
        for (std::uint32_t bone = 0; bone < bones; ++bone) {
            parent = createJoint(world, parent, bone);
            joints.push_back(parent);
        }
        const bool queued =
            world.commands()
                .create(
                    {},
                    [&world, &guid, joints = std::move(joints)](const entt::entity entity) {
                        hbn::SkinBinding binding;
                        binding.joints = joints;
                        binding.inverseBindMatrices.assign(joints.size(), hbn::Mat4::identity());
                        world.registry().emplace<hbn::SkinBinding>(entity, std::move(binding));
                        hbn::AnimationPlayer player;
                        player.clips = {guid};
                        world.registry().emplace<hbn::AnimationPlayer>(entity, std::move(player));
                    })
                .valid();
        if (!queued) {
            error = "failed to queue animated instance";
            return false;
        }
    }
    world.commands().flush(world.registry());
    return true;
}

double milliseconds(const std::chrono::steady_clock::time_point begin,
                    const std::chrono::steady_clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - begin).count();
}
#endif

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        return 2;
    }

#if !defined(HBN_HAS_ANIM)
    std::fprintf(stderr, "animator bench: AnimancerCpp is unavailable\n");
    return kUnavailable;
#else
    hbn::asset::AssetGuid guid;
    guid.bytes[0] = 0x71;
    guid.bytes[15] = 0x5a;

    const std::vector<std::uint8_t> bytes = encodeBenchClip(options.bones);
    const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(bytes.data()),
                                          bytes.size());
    hbn::scene::AnimatorSystem animator;
    std::string error;
    if (!animator.decodeClip(guid, data, &error)) {
        std::fprintf(stderr, "animator bench: clip decode failed: %s\n", error.c_str());
        return kUnavailable;
    }

    hbn::World world;
    if (!buildWorld(world, options.instances, options.bones, guid, error)) {
        std::fprintf(stderr, "animator bench: %s\n", error.c_str());
        return 1;
    }

    for (std::uint32_t frame = 0; frame < options.warmup; ++frame) {
        if (!animator.update(world, 1.0f / 60.0f, &error)) {
            std::fprintf(stderr, "animator bench: warmup failed: %s\n", error.c_str());
            return 1;
        }
    }

    std::vector<double> wallSamples;
    wallSamples.reserve(options.frames);
    for (std::uint32_t frame = 0; frame < options.frames; ++frame) {
        const auto wallBegin = std::chrono::steady_clock::now();
        const bool updated = animator.update(world, 1.0f / 60.0f, &error);
        const auto wallEnd = std::chrono::steady_clock::now();
        if (!updated) {
            std::fprintf(stderr, "animator bench: update failed: %s\n", error.c_str());
            return 1;
        }
        wallSamples.push_back(milliseconds(wallBegin, wallEnd));
    }
    const hbn::scene::AnimatorStats& stats = animator.stats();
    const std::size_t expectedBones = static_cast<std::size_t>(options.instances) * options.bones;
    if (stats.animators != options.instances || stats.sampled != options.instances ||
        stats.bonesWritten != expectedBones || stats.failed != 0) {
        std::fprintf(stderr,
                     "animator bench: unexpected stats animators=%zu sampled=%zu bones=%zu "
                     "failed=%zu\n",
                     stats.animators, stats.sampled, stats.bonesWritten, stats.failed);
        return 1;
    }

    std::sort(wallSamples.begin(), wallSamples.end());
    const std::size_t p10Index = wallSamples.size() / 10;
    const std::size_t medianIndex = wallSamples.size() / 2;
    const std::size_t p95Index = std::min(
        wallSamples.size() - 1,
        static_cast<std::size_t>(std::ceil(static_cast<double>(wallSamples.size()) * 0.95) - 1.0));
    std::printf("animator bench: instances=%u bones=%u frames=%u wall-min=%.4fms "
                "wall-p10=%.4fms wall-median=%.4fms wall-p95=%.4fms budget=%.4fms\n",
                options.instances, options.bones, options.frames, wallSamples.front(),
                wallSamples[p10Index], wallSamples[medianIndex], wallSamples[p95Index],
                options.budgetMs);
    return wallSamples[p10Index] <= options.budgetMs ? 0 : 1;
#endif
}
