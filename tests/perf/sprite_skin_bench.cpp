#include <hbn/asset/render_assets.hpp>
#include <hbn/scene/sprite_geometry.hpp>
#include <hbn/scene/sprite_skin.hpp>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using hbn::Mat4;
using hbn::SpriteRenderer;
using hbn::asset::SpriteView;
using hbn::asset::kMaxSpriteSkinColumns;
using hbn::asset::kMaxSpriteSkinRows;
using hbn::scene::SpriteGeometry;
using hbn::scene::SpriteSkinQuad;
using hbn::scene::buildSpriteBoneBindMatrices;
using hbn::scene::buildSpriteGeometry;
using hbn::scene::buildSpriteSkinGeometry;

namespace {

constexpr int kUnavailable = 77;

struct Options {
    std::uint32_t instances = 1000;
    std::uint32_t bones = 8;
    std::uint32_t columns = 16;
    std::uint32_t rows = 16;
    std::uint32_t warmup = 5;
    std::uint32_t repeats = 7;
    double budgetMs = 50.0;
};

bool parseU32(const char* text, std::uint32_t& value) {
    char* end = nullptr;
    errno = 0;
    const unsigned long parsed = std::strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || parsed == 0 ||
        parsed > UINT32_MAX) {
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
        } else if (std::strncmp(argv[index], "--columns=", 10) == 0) {
            if (!parseU32(argv[index] + 10, options.columns)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--rows=", 7) == 0) {
            if (!parseU32(argv[index] + 7, options.rows)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--warmup=", 9) == 0) {
            if (!parseU32(argv[index] + 9, options.warmup)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--repeats=", 10) == 0) {
            if (!parseU32(argv[index] + 10, options.repeats)) {
                return false;
            }
        } else if (std::strncmp(argv[index], "--budget-ms=", 12) == 0) {
            char* end = nullptr;
            options.budgetMs = std::strtod(argv[index] + 12, &end);
            if (end == argv[index] + 12 || *end != '\0' || options.budgetMs <= 0.0) {
                return false;
            }
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[index]);
            return false;
        }
    }
    return options.repeats > 0U && options.bones <= 64U &&
           options.columns <= kMaxSpriteSkinColumns &&
           options.rows <= kMaxSpriteSkinRows;
}

double milliseconds(const std::chrono::steady_clock::time_point begin,
                    const std::chrono::steady_clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - begin).count();
}

bool buildFixture(const Options& options, SpriteView& view, SpriteGeometry& geometry,
                  std::vector<Mat4>& pose) {
    view.valid = true;
    view.rect = {0.0F, 0.0F, 64.0F, 64.0F};
    view.pivot = {0.5F, 0.5F};
    view.pixelsPerUnit = 32.0F;
    view.textureWidth = 64;
    view.textureHeight = 64;
    view.bones.reserve(options.bones);
    for (std::uint32_t index = 0; index < options.bones; ++index) {
        view.bones.push_back({"bone" + std::to_string(index),
                              "Bone " + std::to_string(index), "",
                              {32.0F, 8.0F + static_cast<float>(index) * 2.0F}, 0.0F, 1.0F});
    }
    view.skin.columns = options.columns;
    view.skin.rows = options.rows;
    const std::size_t pointCount =
        static_cast<std::size_t>(options.columns + 1U) * (options.rows + 1U);
    view.skin.vertices.resize(pointCount);
    for (std::size_t index = 0; index < pointCount; ++index) {
        hbn::asset::SpriteSkinVertexView& vertex = view.skin.vertices[index];
        vertex.count = 2;
        vertex.influences[0] = {static_cast<std::uint16_t>(index % options.bones), 0.5F};
        vertex.influences[1] = {static_cast<std::uint16_t>((index + 1U) % options.bones), 0.5F};
    }

    SpriteRenderer renderer;
    renderer.size = {2.0F, 2.0F};
    geometry = buildSpriteGeometry(view, renderer);
    if (geometry.quads.empty()) {
        return false;
    }
    std::string error;
    if (!buildSpriteBoneBindMatrices(view, Mat4::identity(), geometry.targetSize, pose, &error)) {
        std::fprintf(stderr, "sprite skin bind failed: %s\n", error.c_str());
        return false;
    }
    for (std::size_t index = 0; index < pose.size(); ++index) {
        pose[index].values[12] += 0.05F * std::sin(static_cast<float>(index));
        pose[index].values[13] += 0.05F * std::cos(static_cast<float>(index));
    }
    return true;
}

double measure(const Options& options, const SpriteView& view,
               const SpriteGeometry& geometry, const std::vector<Mat4>& pose,
               std::vector<double>& samples, double& checksum) {
    std::vector<SpriteSkinQuad> quads;
    std::string error;
    for (std::uint32_t warmup = 0; warmup < options.warmup; ++warmup) {
        for (std::uint32_t instance = 0; instance < options.instances; ++instance) {
            if (!buildSpriteSkinGeometry(view, geometry, Mat4::identity(), false, false, pose,
                                         quads, &error)) {
                std::fprintf(stderr, "sprite skin failed: %s\n", error.c_str());
                return -1.0;
            }
        }
    }
    for (std::uint32_t repeat = 0; repeat < options.repeats; ++repeat) {
        const auto begin = std::chrono::steady_clock::now();
        for (std::uint32_t instance = 0; instance < options.instances; ++instance) {
            if (!buildSpriteSkinGeometry(view, geometry, Mat4::identity(), false, false, pose,
                                         quads, &error)) {
                std::fprintf(stderr, "sprite skin failed: %s\n", error.c_str());
                return -1.0;
            }
            if (!quads.empty()) {
                checksum += static_cast<double>(quads.front()[0].x);
            }
        }
        samples.push_back(milliseconds(begin, std::chrono::steady_clock::now()));
    }
    return samples.empty() ? -1.0 : 0.0;
}

} // namespace

int main(const int argc, char** argv) {
    Options options;
    if (!parseOptions(argc, argv, options)) {
        std::fprintf(stderr, "invalid sprite skin benchmark options\n");
        return 2;
    }

    SpriteView view;
    SpriteGeometry geometry;
    std::vector<Mat4> pose;
    if (!buildFixture(options, view, geometry, pose)) {
        return kUnavailable;
    }

    std::vector<double> samples;
    samples.reserve(options.repeats);
    double checksum = 0.0;
    if (measure(options, view, geometry, pose, samples, checksum) < 0.0) {
        return 1;
    }
    std::sort(samples.begin(), samples.end());
    const std::size_t medianIndex = samples.size() / 2U;
    const std::size_t p10Index = samples.size() / 10U;
    std::printf(
        "sprite skin bench: instances=%u bones=%u grid=%ux%u instances_per_frame=%u "
        "median=%.4fms p10=%.4fms budget=%.4fms checksum=%.3f\n",
        options.instances, options.bones, options.columns, options.rows, options.instances,
        samples[medianIndex], samples[p10Index], options.budgetMs, checksum);
    return samples[p10Index] <= options.budgetMs ? 0 : 1;
}
