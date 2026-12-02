#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

namespace hbn::render {

class RenderDevice;

struct UiVertex {
    float x = 0.0f;
    float y = 0.0f;
    float u = 0.0f;
    float v = 0.0f;
    std::uint32_t rgba = 0xffffffffu;
};

struct UiScissor {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t width = 0;
    std::int32_t height = 0;
    bool enabled = false;
};

using UiTextureId = std::uint64_t;
using UiLayerId = std::uint32_t;

enum class UiFilterKind : std::uint8_t { Opacity, ColorMatrix, Blur, DropShadow, MaskImage };
enum class UiClipMaskOperation : std::uint8_t { Set, SetInverse, Intersect };

struct UiFilter {
    UiFilterKind kind = UiFilterKind::Opacity;
    float opacity = 1.0f;
    float sigma = 0.0f;
    std::array<float, 2> offset{};
    std::array<float, 4> color{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 16> matrixRows{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                     0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    UiTextureId maskTexture = 0;
};

struct UiTransform {
    std::array<float, 16> matrix{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};

    void apply(float& x, float& y) const noexcept;
};

struct UiFrameStats {
    std::uint32_t drawCalls = 0;
    std::uint32_t vertices = 0;
    std::uint32_t textures = 0;
    std::uint32_t layerPushes = 0;
    std::uint32_t layerComposites = 0;
    std::uint32_t compositeDraws = 0;
    std::uint32_t filterPasses = 0;
    std::uint32_t savedTextures = 0;
    std::uint32_t maskImages = 0;
    std::uint32_t clipMasks = 0;
};

class UiRenderer {
  public:
    UiRenderer();
    ~UiRenderer();

    UiRenderer(const UiRenderer&) = delete;
    UiRenderer& operator=(const UiRenderer&) = delete;
    UiRenderer(UiRenderer&&) = delete;
    UiRenderer& operator=(UiRenderer&&) = delete;

    bool initialize(RenderDevice& device, std::string* error = nullptr);
    void shutdown();
    bool initialized() const noexcept;

    void beginFrame(std::uint16_t width, std::uint16_t height);
    void setScissor(const UiScissor& scissor);
    void draw(std::span<const UiVertex> vertices, std::span<const std::uint32_t> indices,
              UiTextureId texture, float translationX = 0.0f, float translationY = 0.0f,
              const UiTransform* transform = nullptr);
    UiLayerId pushLayer();
    void compositeLayers(UiLayerId source, UiLayerId destination, bool replace,
                         std::span<const UiFilter> filters = {});
    UiTextureId saveLayerAsTexture();
    UiTextureId saveLayerAsMaskImage();
    void setClipMask(bool enabled);
    void drawClipMask(std::span<const UiVertex> vertices, std::span<const std::uint32_t> indices,
                      float translationX, float translationY, const UiTransform* transform,
                      UiClipMaskOperation operation);
    void popLayer();
    void endFrame();

    UiTextureId createTexture(std::span<const std::uint8_t> rgba, std::uint16_t width,
                              std::uint16_t height);
    UiTextureId createTextureFromEncoded(std::span<const std::uint8_t> encoded,
                                         std::uint16_t& width, std::uint16_t& height);
    void destroyTexture(UiTextureId texture);

    const UiFrameStats& lastFrameStats() const noexcept;

  private:
    friend class RenderDevice;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::render
