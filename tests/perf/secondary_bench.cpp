#include <hbn/scene/components.hpp>
#include <hbn/secondary/spring_bone_system.hpp>
#include <hbn/world/world.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct Options {
    std::uint32_t chains = 400;
    std::uint32_t links = 8;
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
        if (std::strncmp(argv[index], "--chains=", 9) == 0) {
            if (!parseU32(argv[index] + 9, options.chains)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--links=", 8) == 0) {
            if (!parseU32(argv[index] + 8, options.links)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--frames=", 9) == 0) {
            if (!parseU32(argv[index] + 9, options.frames)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--warmup=", 9) == 0) {
            if (!parseU32(argv[index] + 9, options.warmup)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--budget-ms=", 12) == 0) {
            char* end = nullptr;
            errno = 0;
            const double parsed = std::strtod(argv[index] + 12, &end);
            if (errno != 0 || end == argv[index] + 12 || *end != '\0' || parsed <= 0.0) {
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

} // namespace

int main(int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::fprintf(stderr, "usage: hbn_secondary_bench [--chains=N] [--links=N] "
                             "[--frames=N] [--warmup=N] [--budget-ms=MS]\n");
        return 2;
    }

    hbn::World world;
    for (std::uint32_t chain = 0; chain < options.chains; ++chain) {
        const hbn::PersistentId owner =
            world.commands().create({}, [&world](const entt::entity entity) {
                world.registry().emplace<hbn::LocalTransform>(entity, hbn::LocalTransform{});
            });
        hbn::PersistentId parent = owner;
        std::vector<hbn::PersistentId> joints;
        joints.reserve(options.links);
        for (std::uint32_t link = 0; link < options.links; ++link) {
            const hbn::PersistentId joint =
                world.commands().create(parent, [&world](const entt::entity entity) {
                    world.registry().emplace<hbn::LocalTransform>(
                        entity, hbn::LocalTransform{{0.0F, 0.25F, 0.0F}});
                });
            joints.push_back(joint);
            parent = joint;
        }
        world.commands().withComponent(
            owner, [&world, joints = std::move(joints)](const entt::entity entity) {
                hbn::SpringBone bone;
                bone.joints = joints;
                hbn::SpringBoneJointSettings settings;
                settings.gravityPower = 0.0F;
                settings.stiffness = 1.0F;
                bone.settings = {settings};
                world.registry().emplace<hbn::SpringBone>(entity, std::move(bone));
            });
    }
    world.endFrame();

    hbn::secondary::SpringBoneSystem system;
    std::string error;
    for (std::uint32_t frame = 0; frame < options.warmup; ++frame) {
        if (!system.update(world, 1.0F / 60.0F, &error)) {
            std::fprintf(stderr, "springbone warmup failed: %s\n", error.c_str());
            return 1;
        }
    }

    std::vector<double> samples;
    samples.reserve(options.frames);
    for (std::uint32_t frame = 0; frame < options.frames; ++frame) {
        const auto begin = std::chrono::steady_clock::now();
        if (!system.update(world, 1.0F / 60.0F, &error)) {
            std::fprintf(stderr, "springbone update failed: %s\n", error.c_str());
            return 1;
        }
        const auto end = std::chrono::steady_clock::now();
        samples.push_back(std::chrono::duration<double, std::milli>(end - begin).count());
    }
    std::sort(samples.begin(), samples.end());
    const double median = samples[samples.size() / 2U];
    const double maximum = samples.back();
    const auto& stats = system.stats();
    std::printf("secondary springbone bench: chains=%zu joints=%zu median_ms=%.3f max_ms=%.3f "
                "budget_ms=%.3f\n",
                stats.chains, stats.joints, median, maximum, options.budgetMs);
    if (median > options.budgetMs) {
        std::fprintf(stderr, "springbone median exceeds budget\n");
        return 1;
    }
    return 0;
}
