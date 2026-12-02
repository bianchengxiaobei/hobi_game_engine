#pragma once

#include <hbn/scene/components.hpp>

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {
class World;
}

namespace hbn::physics {

struct ConvexDecompositionSettings {
    std::uint32_t maxParts = 16;
    std::uint32_t maxVerticesPerPart = 64;
    float quality = 0.75F;
};

struct ConvexDecomposition {
    std::uint64_t sourceHash = 0;
    ConvexDecompositionSettings settings;
    std::vector<CompoundPart> parts;
};

std::uint64_t hashConvexMesh(std::span<const Vec3> vertices,
                             std::span<const std::uint32_t> indices) noexcept;

bool decomposeConvexMesh(std::span<const Vec3> vertices, std::span<const std::uint32_t> indices,
                         const ConvexDecompositionSettings& settings,
                         ConvexDecomposition& decomposition, std::string* error = nullptr);

std::string encodeConvexDecompositionSidecar(const ConvexDecomposition& decomposition);

bool decodeConvexDecompositionSidecar(std::string_view text,
                                      const ConvexDecompositionSettings& expectedSettings,
                                      std::uint64_t expectedSourceHash,
                                      ConvexDecomposition& decomposition,
                                      std::string* error = nullptr);

bool loadConvexDecompositionSidecar(const std::filesystem::path& path,
                                    const ConvexDecompositionSettings& expectedSettings,
                                    std::uint64_t expectedSourceHash,
                                    ConvexDecomposition& decomposition,
                                    std::string* error = nullptr);

bool applyConvexDecomposition(World& world, PersistentId target,
                              const ConvexDecomposition& decomposition,
                              std::string* error = nullptr);

bool applyConvexDecompositionSidecar(World& world, PersistentId target,
                                     const std::filesystem::path& path,
                                     const ConvexDecompositionSettings& settings,
                                     std::string* error = nullptr);

} // namespace hbn::physics
