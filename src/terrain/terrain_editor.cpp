#include <hbn/terrain/terrain_editor.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <hbn/terrain/terrain_loader.hpp>

namespace hbn::terrain {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

constexpr std::size_t kMaxUndoStrokes = 200;

float clamp01(const float value) noexcept { return std::clamp(value, 0.0f, 1.0f); }

float brushFalloff(const float distance, const float radius, const float hardness) noexcept {
    if (!(radius > 0.0f) || distance > radius) {
        return distance <= 0.0f ? 1.0f : 0.0f;
    }
    const float normalizedHardness = clamp01(hardness);
    if (normalizedHardness >= 1.0f) {
        return 1.0f;
    }
    const float t = clamp01(1.0f - distance / radius);
    return std::pow(t, 2.0f - normalizedHardness * 1.8f);
}

struct Patch {
    bool splat = false;
    std::uint32_t minX = 0;
    std::uint32_t minY = 0;
    std::uint32_t maxX = 0;
    std::uint32_t maxY = 0;
    std::vector<float> heights;
    std::vector<std::uint8_t> weights;
};

struct Stroke {
    std::vector<Patch> patches;
};

std::vector<std::byte> encodeHeightfield(const TerrainAsset& asset,
                                         const TerrainHeightfield& heightfield,
                                         std::string* error) {
    std::vector<std::byte> bytes;
    if (asset.heightmapFormat == TerrainHeightFormat::R16) {
        bytes.reserve(heightfield.heights.size() * 2);
        for (const float value : heightfield.heights) {
            const auto encoded = static_cast<std::uint16_t>(std::lround(clamp01(value) * 65535.0f));
            bytes.push_back(static_cast<std::byte>(encoded & 0xffU));
            bytes.push_back(static_cast<std::byte>((encoded >> 8U) & 0xffU));
        }
        return bytes;
    }
    if (asset.heightmapFormat == TerrainHeightFormat::R32) {
        bytes.reserve(heightfield.heights.size() * 4);
        for (const float value : heightfield.heights) {
            const std::uint32_t encoded = std::bit_cast<std::uint32_t>(value);
            bytes.push_back(static_cast<std::byte>(encoded & 0xffU));
            bytes.push_back(static_cast<std::byte>((encoded >> 8U) & 0xffU));
            bytes.push_back(static_cast<std::byte>((encoded >> 16U) & 0xffU));
            bytes.push_back(static_cast<std::byte>((encoded >> 24U) & 0xffU));
        }
        return bytes;
    }
    fail(error, "terrain heightmap format is unsupported");
    return {};
}

std::filesystem::path resolvePayload(const std::filesystem::path& descriptorPath,
                                     const std::string& address) {
    const std::filesystem::path payload(address);
    if (payload.is_absolute()) {
        return payload;
    }
    return descriptorPath.parent_path() / payload;
}

bool writePayload(const std::filesystem::path& path, const std::vector<std::byte>& bytes,
                  std::string* error) {
    std::error_code code;
    if (!path.parent_path().empty()) {
        std::filesystem::create_directories(path.parent_path(), code);
        if (code) {
            return fail(error, "failed to create terrain payload directory: " +
                                   path.parent_path().string());
        }
    }
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        return fail(error, "failed to open terrain payload for writing: " + path.string());
    }
    output.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    if (!output) {
        return fail(error, "failed to write terrain payload: " + path.string());
    }
    return true;
}

} // namespace

struct TerrainEditor::Impl {
    TerrainAsset asset{};
    TerrainHeightfield heightfield{};
    TerrainSplatMap splatMap{};
    Vec3 origin{};
    TerrainBrushSettings brush{};
    TerrainEditorStats stats{};
    std::vector<Stroke> undo;
    std::vector<Stroke> redo;
    Stroke active;
    bool strokeActive = false;
    bool strokeAnchored = false;
    float anchorX = 0.0f;
    float anchorZ = 0.0f;
    float anchorHeight = 0.0f;
    bool loaded = false;

    std::uint32_t resolution() const noexcept { return asset.resolution; }

    bool sampleHeightAt(const float localX, const float localZ, float& worldHeight) const noexcept {
        if (!(asset.chunkSize > 0.0f) || !(asset.heightScale > 0.0f) ||
            heightfield.heights.empty()) {
            return false;
        }
        const float u = localX / asset.chunkSize;
        const float v = localZ / asset.chunkSize;
        worldHeight = heightfield.sample(u, v) * asset.heightScale;
        return true;
    }

    Patch capture(const bool splat, const std::uint32_t minX, const std::uint32_t minY,
                  const std::uint32_t maxX, const std::uint32_t maxY) const {
        Patch patch;
        patch.splat = splat;
        patch.minX = minX;
        patch.minY = minY;
        patch.maxX = maxX;
        patch.maxY = maxY;
        const std::uint32_t width = maxX - minX + 1;
        const std::uint32_t height = maxY - minY + 1;
        if (splat) {
            patch.weights.resize(static_cast<std::size_t>(width) * height * 4U);
            for (std::uint32_t y = 0; y < height; ++y) {
                for (std::uint32_t x = 0; x < width; ++x) {
                    const std::size_t source =
                        (static_cast<std::size_t>(minY + y) * resolution() + minX + x) * 4U;
                    const std::size_t destination = (static_cast<std::size_t>(y) * width + x) * 4U;
                    for (std::uint32_t channel = 0; channel < 4; ++channel) {
                        patch.weights[destination + channel] = splatMap.weights[source + channel];
                    }
                }
            }
        } else {
            patch.heights.resize(static_cast<std::size_t>(width) * height);
            for (std::uint32_t y = 0; y < height; ++y) {
                for (std::uint32_t x = 0; x < width; ++x) {
                    const std::size_t source =
                        static_cast<std::size_t>(minY + y) * resolution() + minX + x;
                    patch.heights[static_cast<std::size_t>(y) * width + x] =
                        heightfield.heights[source];
                }
            }
        }
        return patch;
    }

    void restore(const Patch& patch) noexcept {
        const std::uint32_t width = patch.maxX - patch.minX + 1;
        const std::uint32_t height = patch.maxY - patch.minY + 1;
        if (patch.splat) {
            for (std::uint32_t y = 0; y < height; ++y) {
                for (std::uint32_t x = 0; x < width; ++x) {
                    const std::size_t destination =
                        (static_cast<std::size_t>(patch.minY + y) * resolution() + patch.minX + x) *
                        4U;
                    const std::size_t source = (static_cast<std::size_t>(y) * width + x) * 4U;
                    for (std::uint32_t channel = 0; channel < 4; ++channel) {
                        splatMap.weights[destination + channel] = patch.weights[source + channel];
                    }
                }
            }
            return;
        }
        for (std::uint32_t y = 0; y < height; ++y) {
            for (std::uint32_t x = 0; x < width; ++x) {
                const std::size_t destination =
                    static_cast<std::size_t>(patch.minY + y) * resolution() + patch.minX + x;
                heightfield.heights[destination] =
                    patch.heights[static_cast<std::size_t>(y) * width + x];
            }
        }
    }

    void markDirty() noexcept { stats.dirty = true; }

    void refreshHistoryStats() noexcept {
        stats.strokes = undo.size();
        stats.redoStrokes = redo.size();
    }

    void trimUndo() noexcept {
        if (undo.size() > kMaxUndoStrokes) {
            undo.erase(undo.begin(), undo.begin() + (undo.size() - kMaxUndoStrokes));
        }
    }

    bool applySplat(const std::uint32_t texelX, const std::uint32_t texelY, const float falloff) {
        if (splatMap.weights.empty() || splatMap.resolution != resolution() ||
            brush.layer >= kTerrainMaxLayers) {
            return false;
        }
        const float add = clamp01(brush.strength) * falloff;
        if (!(add > 0.0f)) {
            return false;
        }
        const std::size_t base = (static_cast<std::size_t>(texelY) * resolution() + texelX) * 4U;
        float weights[4] = {};
        float others = 0.0f;
        for (std::uint32_t channel = 0; channel < 4; ++channel) {
            weights[channel] = static_cast<float>(splatMap.weights[base + channel]);
            if (channel != brush.layer) {
                others += weights[channel];
            }
        }
        const float target = std::min(255.0f, weights[brush.layer] + add * 255.0f);
        if (others > 0.0f) {
            const float scale = (255.0f - target) / others;
            for (std::uint32_t channel = 0; channel < 4; ++channel) {
                if (channel != brush.layer) {
                    weights[channel] *= scale;
                }
            }
            weights[brush.layer] = target;
        } else {
            weights[brush.layer] = 255.0f;
        }
        int total = 0;
        std::uint8_t encoded[4] = {};
        for (std::uint32_t channel = 0; channel < 4; ++channel) {
            encoded[channel] =
                static_cast<std::uint8_t>(std::lround(std::clamp(weights[channel], 0.0f, 255.0f)));
            total += encoded[channel];
        }
        if (total != 255) {
            const int delta = 255 - total;
            std::uint32_t channel = brush.layer;
            for (std::uint32_t candidate = 0; candidate < 4; ++candidate) {
                const std::uint32_t index = (brush.layer + candidate) % 4U;
                if (delta > 0 && encoded[index] < 255) {
                    channel = index;
                    break;
                }
                if (delta < 0 && encoded[index] >= static_cast<std::uint32_t>(-delta)) {
                    channel = index;
                    break;
                }
            }
            encoded[channel] = static_cast<std::uint8_t>(
                std::clamp(static_cast<int>(encoded[channel]) + delta, 0, 255));
        }
        bool changed = false;
        for (std::uint32_t channel = 0; channel < 4; ++channel) {
            if (splatMap.weights[base + channel] != encoded[channel]) {
                changed = true;
                break;
            }
        }
        if (!changed) {
            return false;
        }
        for (std::uint32_t channel = 0; channel < 4; ++channel) {
            splatMap.weights[base + channel] = encoded[channel];
        }
        return true;
    }

    bool applyHeight(const std::uint32_t texelX, const std::uint32_t texelY, const float falloff) {
        const std::size_t index = static_cast<std::size_t>(texelY) * resolution() + texelX;
        const float localX = static_cast<float>(texelX) / (resolution() - 1) * asset.chunkSize;
        const float localZ = static_cast<float>(texelY) / (resolution() - 1) * asset.chunkSize;
        const float previous = heightfield.heights[index];
        float next = previous;
        const float strength = std::max(brush.strength, 0.0f);
        switch (brush.mode) {
        case TerrainBrushMode::Raise:
            next += strength * falloff / asset.heightScale;
            break;
        case TerrainBrushMode::Lower:
            next -= strength * falloff / asset.heightScale;
            break;
        case TerrainBrushMode::Smooth: {
            float sum = 0.0f;
            std::uint32_t count = 0;
            for (int offsetY = -1; offsetY <= 1; ++offsetY) {
                for (int offsetX = -1; offsetX <= 1; ++offsetX) {
                    if (offsetX == 0 && offsetY == 0) {
                        continue;
                    }
                    const int sampleX = static_cast<int>(texelX) + offsetX;
                    const int sampleY = static_cast<int>(texelY) + offsetY;
                    if (sampleX < 0 || sampleY < 0 || sampleX >= static_cast<int>(resolution()) ||
                        sampleY >= static_cast<int>(resolution())) {
                        continue;
                    }
                    sum += heightfield.heights[static_cast<std::size_t>(sampleY) * resolution() +
                                               static_cast<std::size_t>(sampleX)];
                    ++count;
                }
            }
            if (count != 0) {
                const float average = sum / static_cast<float>(count);
                next = previous + (average - previous) * clamp01(strength) * falloff;
            }
            break;
        }
        case TerrainBrushMode::Flatten:
            next = previous + (clamp01(brush.targetHeight / asset.heightScale) - previous) *
                                  clamp01(strength) * falloff;
            break;
        case TerrainBrushMode::Slope: {
            if (!strokeAnchored) {
                return false;
            }
            const float angle = brush.slopeAngleDegrees * 3.14159265358979323846f / 180.0f;
            const float slope = std::tan(std::clamp(angle, -1.5f, 1.5f));
            const float directionX = std::cos(brush.slopeDirectionRadians);
            const float directionZ = std::sin(brush.slopeDirectionRadians);
            const float targetWorld = anchorHeight + slope * ((localX - anchorX) * directionX +
                                                              (localZ - anchorZ) * directionZ);
            next = previous + (clamp01(targetWorld / asset.heightScale) - previous) *
                                  clamp01(strength) * falloff;
            break;
        }
        case TerrainBrushMode::Splat:
            return false;
        }
        next = clamp01(next);
        if (std::abs(next - previous) <= 1.0e-7f) {
            return false;
        }
        heightfield.heights[index] = next;
        return true;
    }

    bool applyAt(const float localX, const float localZ) {
        if (!loaded || !(asset.chunkSize > 0.0f) || !(asset.heightScale > 0.0f)) {
            return false;
        }
        if (brush.mode == TerrainBrushMode::Splat && splatMap.weights.empty()) {
            return false;
        }
        if (!strokeActive) {
            beginStroke();
        }
        if (brush.mode == TerrainBrushMode::Slope && !strokeAnchored) {
            strokeAnchored = true;
            anchorX = localX;
            anchorZ = localZ;
            if (!sampleHeightAt(localX, localZ, anchorHeight)) {
                return false;
            }
        }
        const float radiusTexels =
            std::max(brush.radius, 0.0f) / asset.chunkSize * (resolution() - 1);
        const float centerU = std::clamp(localX / asset.chunkSize, 0.0f, 1.0f) * (resolution() - 1);
        const float centerV = std::clamp(localZ / asset.chunkSize, 0.0f, 1.0f) * (resolution() - 1);
        if (localX < 0.0f || localX > asset.chunkSize || localZ < 0.0f ||
            localZ > asset.chunkSize) {
            return false;
        }
        const auto minX = static_cast<std::uint32_t>(
            std::clamp(std::floor(centerU - radiusTexels), 0.0f, resolution() - 1.0f));
        const auto maxX = static_cast<std::uint32_t>(
            std::clamp(std::ceil(centerU + radiusTexels), 0.0f, resolution() - 1.0f));
        const auto minY = static_cast<std::uint32_t>(
            std::clamp(std::floor(centerV - radiusTexels), 0.0f, resolution() - 1.0f));
        const auto maxY = static_cast<std::uint32_t>(
            std::clamp(std::ceil(centerV + radiusTexels), 0.0f, resolution() - 1.0f));
        if (minX > maxX || minY > maxY) {
            return false;
        }
        const bool splat = brush.mode == TerrainBrushMode::Splat;
        Patch patch = capture(splat, minX, minY, maxX, maxY);
        bool changed = false;
        for (std::uint32_t y = minY; y <= maxY; ++y) {
            for (std::uint32_t x = minX; x <= maxX; ++x) {
                const float dx = static_cast<float>(x) - centerU;
                const float dy = static_cast<float>(y) - centerV;
                const float distance = std::sqrt(dx * dx + dy * dy);
                const float falloff = brushFalloff(distance, radiusTexels, brush.hardness);
                if (!(falloff > 0.0f)) {
                    continue;
                }
                changed |= splat ? applySplat(x, y, falloff) : applyHeight(x, y, falloff);
            }
        }
        if (changed) {
            active.patches.push_back(std::move(patch));
        }
        return changed;
    }

    void beginStroke() {
        if (strokeActive) {
            endStroke();
        }
        active.patches.clear();
        strokeActive = true;
        strokeAnchored = false;
    }

    void endStroke() {
        if (!strokeActive) {
            return;
        }
        strokeActive = false;
        if (active.patches.empty()) {
            return;
        }
        undo.push_back(std::move(active));
        active = {};
        redo.clear();
        trimUndo();
        markDirty();
        refreshHistoryStats();
    }

    bool undoStroke() {
        if (strokeActive) {
            endStroke();
        }
        if (undo.empty()) {
            return false;
        }
        Stroke stroke = std::move(undo.back());
        undo.pop_back();
        Stroke redoStroke;
        redoStroke.patches.resize(stroke.patches.size());
        for (std::size_t index = stroke.patches.size(); index-- > 0;) {
            const Patch& patch = stroke.patches[index];
            redoStroke.patches[index] =
                capture(patch.splat, patch.minX, patch.minY, patch.maxX, patch.maxY);
            restore(patch);
        }
        redo.push_back(std::move(redoStroke));
        markDirty();
        refreshHistoryStats();
        return true;
    }

    bool redoStroke() {
        if (redo.empty()) {
            return false;
        }
        Stroke stroke = std::move(redo.back());
        redo.pop_back();
        Stroke undoStroke;
        undoStroke.patches.resize(stroke.patches.size());
        for (std::size_t index = 0; index < stroke.patches.size(); ++index) {
            const Patch& patch = stroke.patches[index];
            undoStroke.patches[index] =
                capture(patch.splat, patch.minX, patch.minY, patch.maxX, patch.maxY);
            restore(patch);
        }
        undo.push_back(std::move(undoStroke));
        trimUndo();
        markDirty();
        refreshHistoryStats();
        return true;
    }
};

TerrainEditor::TerrainEditor() : impl_(std::make_unique<Impl>()) {}
TerrainEditor::~TerrainEditor() = default;

bool TerrainEditor::load(const std::filesystem::path& descriptorPath, const Vec3 origin,
                         std::string* error) {
    TerrainService service;
    if (!loadTerrainService(descriptorPath, origin, service, error)) {
        return false;
    }
    return load(service.asset(), service.heightfield(), service.splatMap(), service.origin(),
                error);
}

bool TerrainEditor::load(TerrainAsset asset, TerrainHeightfield heightfield,
                         TerrainSplatMap splatMap, const Vec3 origin, std::string* error) {
    if (!(asset.chunkSize > 0.0f) || !(asset.heightScale > 0.0f) ||
        !std::isfinite(asset.chunkSize) || !std::isfinite(asset.heightScale)) {
        return fail(error, "terrain editor dimensions are invalid");
    }
    if (asset.resolution < 2 || asset.resolution > kTerrainMaxResolution ||
        heightfield.resolution != asset.resolution ||
        heightfield.heights.size() !=
            static_cast<std::size_t>(heightfield.resolution) * heightfield.resolution) {
        return fail(error, "terrain editor heightfield does not match the asset");
    }
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) {
        return fail(error, "terrain editor origin is invalid");
    }
    for (const float value : heightfield.heights) {
        if (!std::isfinite(value)) {
            return fail(error, "terrain editor heightfield contains non-finite values");
        }
    }
    if (!splatMap.weights.empty()) {
        if (splatMap.resolution != asset.resolution ||
            splatMap.weights.size() !=
                static_cast<std::size_t>(splatMap.resolution) * splatMap.resolution * 4U) {
            return fail(error, "terrain editor splat map does not match the asset");
        }
    }
    impl_->asset = std::move(asset);
    impl_->heightfield = std::move(heightfield);
    impl_->splatMap = std::move(splatMap);
    impl_->origin = origin;
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->active = {};
    impl_->strokeActive = false;
    impl_->strokeAnchored = false;
    impl_->stats = {};
    impl_->stats.width = impl_->asset.resolution;
    impl_->stats.height = impl_->asset.resolution;
    impl_->loaded = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TerrainEditor::save(const std::filesystem::path& descriptorPath, std::string* error) const {
    if (!impl_->loaded) {
        return fail(error, "terrain editor has no terrain loaded");
    }
    if (impl_->asset.heightmapAddress.empty()) {
        return fail(error, "terrain heightmap address is empty");
    }
    const std::vector<std::byte> heights =
        encodeHeightfield(impl_->asset, impl_->heightfield, error);
    if (heights.empty()) {
        return false;
    }
    if (!writePayload(resolvePayload(descriptorPath, impl_->asset.heightmapAddress), heights,
                      error)) {
        return false;
    }
    if (!impl_->splatMap.weights.empty()) {
        if (impl_->asset.splatAddress.empty()) {
            return fail(error, "terrain splat address is empty");
        }
        std::vector<std::byte> splat(impl_->splatMap.weights.size());
        for (std::size_t index = 0; index < impl_->splatMap.weights.size(); ++index) {
            splat[index] = static_cast<std::byte>(impl_->splatMap.weights[index]);
        }
        if (!writePayload(resolvePayload(descriptorPath, impl_->asset.splatAddress), splat,
                          error)) {
            return false;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool TerrainEditor::applyTo(TerrainService& service, std::string* error) const {
    if (!impl_->loaded) {
        return fail(error, "terrain editor has no terrain loaded");
    }
    if (!service.configure(impl_->asset, impl_->heightfield, impl_->origin, error)) {
        return false;
    }
    if (!impl_->splatMap.weights.empty() && !service.setSplatMap(impl_->splatMap, error)) {
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void TerrainEditor::setBrush(TerrainBrushSettings brush) noexcept { impl_->brush = brush; }

const TerrainBrushSettings& TerrainEditor::brush() const noexcept { return impl_->brush; }

void TerrainEditor::beginStroke() { impl_->beginStroke(); }

void TerrainEditor::endStroke() { impl_->endStroke(); }

bool TerrainEditor::paint(const float localX, const float localZ) {
    return impl_->applyAt(localX, localZ);
}

bool TerrainEditor::paintWorld(const Vec3 worldPosition) {
    return impl_->applyAt(worldPosition.x - impl_->origin.x, worldPosition.z - impl_->origin.z);
}

bool TerrainEditor::undo() { return impl_->undoStroke(); }

bool TerrainEditor::redo() { return impl_->redoStroke(); }

bool TerrainEditor::canUndo() const noexcept { return !impl_->undo.empty(); }

bool TerrainEditor::canRedo() const noexcept { return !impl_->redo.empty(); }

void TerrainEditor::clearHistory() noexcept {
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->active = {};
    impl_->strokeActive = false;
    impl_->strokeAnchored = false;
    impl_->refreshHistoryStats();
}

const TerrainAsset& TerrainEditor::asset() const noexcept { return impl_->asset; }

const TerrainHeightfield& TerrainEditor::heightfield() const noexcept { return impl_->heightfield; }

const TerrainSplatMap& TerrainEditor::splatMap() const noexcept { return impl_->splatMap; }

Vec3 TerrainEditor::origin() const noexcept { return impl_->origin; }

const TerrainEditorStats& TerrainEditor::stats() const noexcept { return impl_->stats; }

bool TerrainEditor::dirty() const noexcept { return impl_->stats.dirty; }

} // namespace hbn::terrain
