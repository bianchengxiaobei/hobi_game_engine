#include <hbn/vegetation/vegetation_density_editor.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <hbn/vegetation/vegetation_asset.hpp>

namespace hbn::vegetation {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool readFile(const std::filesystem::path& path, std::vector<std::byte>& out, std::string* error) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) {
        return fail(error, "failed to open vegetation file: " + path.string());
    }
    const std::streamoff size = input.tellg();
    if (size < 0) {
        return fail(error, "failed to size vegetation file: " + path.string());
    }
    out.resize(static_cast<std::size_t>(size));
    input.seekg(0, std::ios::beg);
    if (!out.empty() &&
        !input.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(size))) {
        return fail(error, "failed to read vegetation file: " + path.string());
    }
    return true;
}

std::size_t channels(const VegetationDensity& density) noexcept {
    return density.format == VegetationDensityFormat::RGBA8 ? 4 : 1;
}

std::size_t densityOffset(const VegetationDensity& density, const std::uint32_t x,
                          const std::uint32_t y) noexcept {
    return (static_cast<std::size_t>(y) * density.width + x) * channels(density);
}

bool validDensity(const VegetationDensity& density) {
    return density.width > 0 && density.height > 0 &&
           density.texels.size() ==
               static_cast<std::size_t>(density.width) * density.height * channels(density);
}

float smoothFalloff(const float distance, const float radius, const float hardness) {
    if (radius <= 0.0f) {
        return 0.0f;
    }
    if (distance >= radius) {
        return 0.0f;
    }
    const float inner = std::clamp(1.0f - hardness, 0.0f, 1.0f) * radius;
    if (distance <= inner) {
        return 1.0f;
    }
    const float t = (distance - inner) / std::max(radius - inner, 1.0e-5f);
    return 1.0f - t * t * (3.0f - 2.0f * t);
}

} // namespace

struct VegetationDensityEditor::Impl {
    struct Snapshot {
        VegetationDensity density;
    };

    VegetationDensity density;
    std::string name;
    VegetationBrushSettings brush;
    std::vector<Snapshot> undo;
    std::vector<Snapshot> redo;
    VegetationDensityEditorStats stats;
    bool dirty = false;
    bool strokeActive = false;

    void refresh() {
        stats.width = density.width;
        stats.height = density.height;
        stats.dirty = dirty;
        stats.paintedTexels = 0;
        stats.min = 0.0f;
        stats.max = 0.0f;
        stats.mean = 0.0f;
        if (!validDensity(density)) {
            return;
        }
        const std::size_t stride = channels(density);
        const std::size_t alpha = stride == 4 ? 3 : 0;
        double sum = 0.0;
        bool first = true;
        for (std::size_t index = alpha; index < density.texels.size(); index += stride) {
            const float value = static_cast<float>(density.texels[index]) / 255.0f;
            if (first) {
                stats.min = value;
                stats.max = value;
                first = false;
            } else {
                stats.min = std::min(stats.min, value);
                stats.max = std::max(stats.max, value);
            }
            sum += value;
            if (value > 0.0f) {
                ++stats.paintedTexels;
            }
        }
        const std::size_t count = static_cast<std::size_t>(density.width) * density.height;
        stats.mean = count == 0 ? 0.0f : static_cast<float>(sum / static_cast<double>(count));
    }

    void pushUndo() {
        undo.push_back(Snapshot{density});
        constexpr std::size_t kMaxUndo = 32;
        if (undo.size() > kMaxUndo) {
            undo.erase(undo.begin());
        }
        redo.clear();
    }

    bool apply(const float u, const float v, const float target, const bool eraseMode) {
        if (!validDensity(density)) {
            return false;
        }
        const float clampedU = std::clamp(u, 0.0f, 1.0f);
        const float clampedV = std::clamp(v, 0.0f, 1.0f);
        const float centerX = clampedU * static_cast<float>(density.width - 1);
        const float centerY = clampedV * static_cast<float>(density.height - 1);
        const float radius = std::max(brush.radius, 0.0f);
        if (radius <= 0.0f) {
            return false;
        }
        const auto minX = static_cast<std::uint32_t>(std::max(0.0f, std::floor(centerX - radius)));
        const auto minY = static_cast<std::uint32_t>(std::max(0.0f, std::floor(centerY - radius)));
        const auto maxX = static_cast<std::uint32_t>(
            std::min(static_cast<float>(density.width - 1), std::ceil(centerX + radius)));
        const auto maxY = static_cast<std::uint32_t>(
            std::min(static_cast<float>(density.height - 1), std::ceil(centerY + radius)));
        const float targetValue = eraseMode ? 0.0f : std::clamp(target, 0.0f, 1.0f);
        const std::size_t stride = channels(density);
        const std::size_t alpha = stride == 4 ? 3 : 0;
        bool changed = false;
        for (std::uint32_t y = minY; y <= maxY; ++y) {
            for (std::uint32_t x = minX; x <= maxX; ++x) {
                const float dx = static_cast<float>(x) - centerX;
                const float dy = static_cast<float>(y) - centerY;
                const float falloff =
                    smoothFalloff(std::sqrt(dx * dx + dy * dy), radius, brush.hardness);
                if (falloff <= 0.0f) {
                    continue;
                }
                const std::size_t offset = densityOffset(density, x, y) + alpha;
                const float oldValue = static_cast<float>(density.texels[offset]) / 255.0f;
                const float alphaValue = std::clamp(brush.strength * falloff, 0.0f, 1.0f);
                const float value = oldValue + (targetValue - oldValue) * alphaValue;
                const auto encoded =
                    static_cast<std::uint8_t>(std::clamp(std::lround(value * 255.0f), 0L, 255L));
                if (density.texels[offset] != encoded) {
                    density.texels[offset] = encoded;
                    changed = true;
                }
            }
        }
        if (changed) {
            dirty = true;
            refresh();
        }
        return changed;
    }
};

VegetationDensityEditor::VegetationDensityEditor() : impl_(std::make_unique<Impl>()) {}
VegetationDensityEditor::~VegetationDensityEditor() = default;

bool VegetationDensityEditor::load(const std::filesystem::path& descriptorPath,
                                   const std::size_t layerIndex, const std::uint32_t width,
                                   const std::uint32_t height, std::string* error) {
    std::vector<std::byte> descriptorBytes;
    if (!readFile(descriptorPath, descriptorBytes, error)) {
        return false;
    }
    VegetationAsset asset;
    if (!parseVegetationAsset(descriptorBytes, asset, error)) {
        return false;
    }
    if (layerIndex >= asset.layers.size()) {
        return fail(error, "vegetation density layer index is out of range");
    }
    const std::string& address = asset.layers[layerIndex].density.address;
    std::filesystem::path densityPath(address);
    if (densityPath.is_relative()) {
        densityPath = descriptorPath.parent_path() / densityPath;
    }
    std::vector<std::byte> densityBytes;
    if (!readFile(densityPath, densityBytes, error)) {
        return false;
    }
    VegetationDensity decoded;
    if (!decodeVegetationDensity(densityBytes, width, height,
                                 asset.layers[layerIndex].density.format, decoded, error)) {
        return false;
    }
    if (!loadDensity(std::move(decoded), asset.name)) {
        return fail(error, "vegetation density is invalid");
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool VegetationDensityEditor::loadDensity(VegetationDensity density, std::string name) {
    if (!validDensity(density)) {
        return false;
    }
    impl_->density = std::move(density);
    impl_->name = std::move(name);
    impl_->undo.clear();
    impl_->redo.clear();
    impl_->dirty = false;
    impl_->strokeActive = false;
    impl_->refresh();
    return true;
}

bool VegetationDensityEditor::save(const std::filesystem::path& path, std::string* error) {
    if (!validDensity(impl_->density)) {
        return fail(error, "vegetation density is empty");
    }
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        return fail(error, "failed to open vegetation density for write: " + path.string());
    }
    output.write(reinterpret_cast<const char*>(impl_->density.texels.data()),
                 static_cast<std::streamsize>(impl_->density.texels.size()));
    if (!output) {
        return fail(error, "failed to write vegetation density: " + path.string());
    }
    impl_->dirty = false;
    impl_->refresh();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void VegetationDensityEditor::setBrush(VegetationBrushSettings brush) noexcept {
    impl_->brush = brush;
}

const VegetationBrushSettings& VegetationDensityEditor::brush() const noexcept {
    return impl_->brush;
}

void VegetationDensityEditor::beginStroke() {
    if (!impl_->strokeActive) {
        impl_->pushUndo();
        impl_->strokeActive = true;
    }
}

void VegetationDensityEditor::endStroke() { impl_->strokeActive = false; }

bool VegetationDensityEditor::paint(const float u, const float v) {
    if (!impl_->strokeActive) {
        beginStroke();
    }
    return impl_->apply(u, v, impl_->brush.density, false);
}

bool VegetationDensityEditor::erase(const float u, const float v) {
    if (!impl_->strokeActive) {
        beginStroke();
    }
    return impl_->apply(u, v, 0.0f, true);
}

bool VegetationDensityEditor::paintWorld(const float x, const float z, const Vec2 cellOrigin,
                                         const float cellExtent, const bool eraseMode) {
    if (!(cellExtent > 0.0f)) {
        return false;
    }
    const float u = (x - cellOrigin.x) / cellExtent;
    const float v = (z - cellOrigin.y) / cellExtent;
    if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) {
        return false;
    }
    if (!impl_->strokeActive) {
        beginStroke();
    }
    return impl_->apply(u, v, impl_->brush.density, eraseMode);
}

bool VegetationDensityEditor::undo() {
    if (impl_->undo.empty()) {
        return false;
    }
    impl_->redo.push_back(Impl::Snapshot{impl_->density});
    impl_->density = std::move(impl_->undo.back().density);
    impl_->undo.pop_back();
    impl_->dirty = true;
    impl_->strokeActive = false;
    impl_->refresh();
    return true;
}

bool VegetationDensityEditor::redo() {
    if (impl_->redo.empty()) {
        return false;
    }
    impl_->undo.push_back(Impl::Snapshot{impl_->density});
    impl_->density = std::move(impl_->redo.back().density);
    impl_->redo.pop_back();
    impl_->dirty = true;
    impl_->strokeActive = false;
    impl_->refresh();
    return true;
}

bool VegetationDensityEditor::canUndo() const noexcept { return !impl_->undo.empty(); }

bool VegetationDensityEditor::canRedo() const noexcept { return !impl_->redo.empty(); }

const VegetationDensity& VegetationDensityEditor::density() const noexcept {
    return impl_->density;
}

const VegetationDensityEditorStats& VegetationDensityEditor::stats() const noexcept {
    return impl_->stats;
}

bool VegetationDensityEditor::dirty() const noexcept { return impl_->dirty; }

const std::string& VegetationDensityEditor::name() const noexcept { return impl_->name; }

} // namespace hbn::vegetation
