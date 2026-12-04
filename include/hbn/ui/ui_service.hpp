#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <hbn/input/ui_input_frame.hpp>
#include <hbn/l10n/localization.hpp>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace hbn {
struct InputService;
}

namespace hbn::asset {
class AssetService;
}

namespace hbn::render {
class RenderDevice;
}

namespace hbn::ui {

using UiDocumentHandle = std::uint32_t;

enum class UiKey : std::uint16_t {
    Unknown = 0,
    Backspace = 8,
    Tab = 9,
    Return = 13,
    Pause = 19,
    Escape = 27,
    Space = 32,
    PageUp = 33,
    PageDown = 34,
    End = 35,
    Home = 36,
    Left = 37,
    Up = 38,
    Right = 39,
    Down = 40,
    Insert = 45,
    Delete = 46,
    Num0 = 48,
    Num1 = 49,
    Num2 = 50,
    Num3 = 51,
    Num4 = 52,
    Num5 = 53,
    Num6 = 54,
    Num7 = 55,
    Num8 = 56,
    Num9 = 57,
    A = 65,
    B = 66,
    C = 67,
    D = 68,
    E = 69,
    F = 70,
    G = 71,
    H = 72,
    I = 73,
    J = 74,
    K = 75,
    L = 76,
    M = 77,
    N = 78,
    O = 79,
    P = 80,
    Q = 81,
    R = 82,
    S = 83,
    T = 84,
    U = 85,
    V = 86,
    W = 87,
    X = 88,
    Y = 89,
    Z = 90,
    F1 = 112,
    F2 = 113,
    F3 = 114,
    F4 = 115,
    F5 = 116,
    F6 = 117,
    F7 = 118,
    F8 = 119,
    F9 = 120,
    F10 = 121,
    F11 = 122,
    F12 = 123,
};

enum class UiModifier : std::uint8_t {
    None = 0,
    Ctrl = 1u << 0,
    Shift = 1u << 1,
    Alt = 1u << 2,
    Meta = 1u << 3,
};

constexpr UiModifier operator|(UiModifier lhs, UiModifier rhs) noexcept {
    return static_cast<UiModifier>(static_cast<std::uint8_t>(lhs) | static_cast<std::uint8_t>(rhs));
}

constexpr bool hasModifier(UiModifier value, UiModifier flag) noexcept {
    return (static_cast<std::uint8_t>(value) & static_cast<std::uint8_t>(flag)) != 0;
}

enum class UiInputType : std::uint8_t {
    PointerMove,
    PointerDown,
    PointerUp,
    PointerWheel,
    PointerLeave,
    KeyDown,
    KeyUp,
    Text,
};

struct UiInputEvent {
    UiInputType type = UiInputType::PointerMove;
    float x = 0.0f;
    float y = 0.0f;
    float wheelX = 0.0f;
    float wheelY = 0.0f;
    UiKey key = UiKey::Unknown;
    char32_t text = 0;
    std::uint8_t button = 0;
    UiModifier modifiers = UiModifier::None;
};

struct UiConfig {
    std::string root;
    std::string font;
    std::string fontFamily = "SegoeUI";
    std::string fallbackFont;
    std::string fallbackFamily = "HBNFallback";
    /// Additional fallback font faces loaded before the first document.
    /// Paths use UiConfig::root; for language-pack raw fonts call loadFonts()
    /// after attachAssetService(). Embedded family names are available to RML.
    std::vector<std::string> fonts;
    /// Invoked after reloadDocuments() has reloaded every document and applied
    /// localization. Callers must re-register click/delegated listeners here.
    std::function<void()> onLocaleChanged;
    std::uint16_t width = 1280;
    std::uint16_t height = 720;
    float scale = 1.0f;
};

class UiService {
  public:
    UiService();
    ~UiService();

    UiService(const UiService&) = delete;
    UiService& operator=(const UiService&) = delete;
    UiService(UiService&&) = delete;
    UiService& operator=(UiService&&) = delete;

    bool initialize(const UiConfig& config, std::string* error = nullptr);
    void shutdown();
    bool initialized() const noexcept;

    bool attachRenderDevice(hbn::render::RenderDevice& device, std::string* error = nullptr);
    void detachRenderDevice();

    UiDocumentHandle loadDocument(std::string_view path, bool show = true,
                                  std::string* error = nullptr);
    UiDocumentHandle loadDocumentFromMemory(std::string_view rml,
                                            std::string_view source = "[memory]", bool show = true,
                                            std::string* error = nullptr);
    void unloadDocument(UiDocumentHandle document);
    void setVisible(UiDocumentHandle document, bool visible);

    /// Returns the most recently loaded document that is still alive, or 0.
    UiDocumentHandle latestDocument() const noexcept;

    /// Finds a live document by its file path or in-memory source string.
    UiDocumentHandle findDocument(std::string_view path) const noexcept;

    /// Returns true when the handle refers to a live document.
    bool documentExists(UiDocumentHandle document) const noexcept;
    /// Returns false for invalid handles; otherwise the last requested visibility.
    bool documentVisible(UiDocumentHandle document, bool& visible) const noexcept;

    /// Reloads every document from its original path or memory source, keeping
    /// document handles stable. Lists/rows and listeners created at runtime are
    /// discarded; UiConfig::onLocaleChanged (or setOnLocaleChanged) is called after
    /// the reload so the caller can rebuild click/value listeners. Releases RmlUi texture/geometry
    /// caches first so images are re-read from the active language pack.
    bool reloadDocuments(std::string* error = nullptr);

    /// Loads additional fallback font faces after UiService::initialize().
    /// Paths go through the file interface, so raw assets in the active
    /// language pack are supported after attachAssetService().
    bool loadFonts(std::span<const std::string> fontPaths, std::string* error = nullptr);
    /// Returns the font paths successfully loaded by initialize()/loadFonts().
    std::vector<std::string> loadedFonts() const;

    bool onClick(UiDocumentHandle document, std::string_view elementId,
                 std::function<void()> callback);

    /// Handles clicks on identified descendants of a container element.
    ///
    /// The callback receives the id of the nearest clicked element with a
    /// non-empty id. The listener stays attached when the container's inner
    /// RML is replaced, so callers may rebuild rows after selection.
    bool onClickDelegated(UiDocumentHandle document, std::string_view containerId,
                          std::function<void(std::string)> callback);

    /// Reports the new form-control value when a change event is emitted.
    /// The listener stays attached until the document is unloaded or reloaded.
    bool onValueChanged(UiDocumentHandle document, std::string_view elementId,
                        std::function<void(std::string)> callback);

    /// Registers a script-facing event listener and keeps it removable by id.
    /// kind: 0=click, 1=delegated click, 2=value changed.
    bool subscribeEvent(UiDocumentHandle document, std::string_view elementId, int kind,
                        int subscriptionId, std::function<void(std::string, std::string)> callback);
    bool unsubscribeEvent(UiDocumentHandle document, int subscriptionId);

    /// Returns true when the document is alive and contains the element id.
    bool elementExists(UiDocumentHandle document, std::string_view elementId) const;

    /// Document handles in load order; handles stay stable across reloadDocuments.
    std::size_t documentCount() const noexcept;
    UiDocumentHandle documentAt(std::size_t index) const noexcept;

    /// Replaces the callback invoked after reloadDocuments() reloads documents.
    void setOnLocaleChanged(std::function<void()> callback);

    /// Returns the nearest non-empty element id under a window-space point.
    std::string elementIdAtPoint(float x, float y) const;

    void setDimensions(std::uint16_t width, std::uint16_t height);
    void setScale(float scale);
    void update(double deltaSeconds);
    bool dispatchInput(const UiInputEvent& event);

    /// Routes InputService's per-frame UI state into RmlUi.
    ///
    /// The input must outlive the attachment. Call pollInput after
    /// InputService::update and before UiService::update.
    void attachInput(hbn::InputService& input);
    void detachInput();
    bool pollInput();
    bool dispatchInputFrame(const hbn::InputUiFrame& frame);

    bool pointerOverUi() const;
    bool textInputFocused() const;
    bool capturesPointer() const;
    bool capturesKeyboard() const;
    bool capturesText() const;

    bool loadLocalization(std::string_view json, std::string* error = nullptr);
    std::string localize(std::string_view key) const;
    bool applyLocalization(UiDocumentHandle document);

    /// Reads relative RmlUi file paths through AssetService::openRaw first and
    /// falls back to UiConfig::root. The asset service must outlive the UI.
    bool attachAssetService(hbn::asset::AssetService& service);
    void detachAssetService();

    /// The service must outlive the attachment. When attached, localize() and
    /// data-l10n use LocalizationService instead of loadLocalization().
    bool attachLocalization(hbn::l10n::LocalizationService& service);
    void detachLocalization();
    bool refreshLocalization();
    bool setLocalizedText(UiDocumentHandle document, std::string_view elementId,
                          std::string_view key,
                          std::span<const hbn::l10n::LocaleArgument> arguments = {});

    /// Declares a value on the "hbn" RmlUi data model before loading documents.
    /// Documents bind with data-model="hbn" and expressions such as {{ title }}.
    bool bindData(std::string_view name, std::string value, std::string* error = nullptr);
    bool setData(std::string_view name, std::string value);
    std::string data(std::string_view name) const;

    void setText(UiDocumentHandle document, std::string_view elementId, std::string_view text);
    std::string text(UiDocumentHandle document, std::string_view elementId) const;

    /// Reads or writes a form control value (input/textarea).
    std::string value(UiDocumentHandle document, std::string_view elementId) const;
    bool setValue(UiDocumentHandle document, std::string_view elementId, std::string_view value);

    /// Applies a single inline CSS property to an element.
    bool setStyle(UiDocumentHandle document, std::string_view elementId, std::string_view property,
                  std::string_view value);

    std::uint16_t width() const noexcept;
    std::uint16_t height() const noexcept;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::ui
