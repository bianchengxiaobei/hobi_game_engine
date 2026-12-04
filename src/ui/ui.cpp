#include <hbn/core/frame_profiler.hpp>
#include <hbn/core/profile.hpp>
#include <hbn/ui/ui_service.hpp>

#include <hbn/core/log.hpp>
#include <hbn/input/input.hpp>
#include <hbn/render/render_device.hpp>
#include <hbn/render/ui_renderer.hpp>

#if defined(HBN_UI_HAS_ASSET)
#include <hbn/asset/asset.hpp>
#endif

#include <tracy/Tracy.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(HBN_HAS_RMLUI)

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif

#include <RmlUi/Core.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/Elements/ElementFormControlInput.h>
#include <RmlUi/Core/Elements/ElementFormControlTextArea.h>
#include <RmlUi/Core/EventListener.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/FileInterface.h>
#include <RmlUi/Core/Input.h>
#include <RmlUi/Core/RenderInterface.h>
#include <RmlUi/Core/StringUtilities.h>

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#endif

namespace hbn::ui {
namespace {

constexpr std::string_view kCategory = "ui";

std::string localizeMissing(std::string_view key) {
    HBN_LOG_WARN(kCategory) << "missing localization key: " << key;
    return std::string(key);
}

#if defined(HBN_HAS_RMLUI)

Rml::String toRml(std::string_view value) { return Rml::String(value); }

bool isTextOnlyElement(Rml::Element* element) {
    const int childCount = element->GetNumChildren();
    for (int index = 0; index < childCount; ++index) {
        Rml::Element* child = element->GetChild(index);
        if (child == nullptr || rmlui_dynamic_cast<Rml::ElementText*>(child) == nullptr) {
            return false;
        }
    }
    return true;
}

std::string_view trimJsonWhitespace(std::string_view text, std::size_t& index) {
    while (index < text.size() && (text[index] == ' ' || text[index] == '\t' ||
                                   text[index] == '\r' || text[index] == '\n')) {
        ++index;
    }
    return text;
}

void appendUtf8(std::string& output, std::uint32_t codepoint) {
    if (codepoint <= 0x7fu) {
        output.push_back(static_cast<char>(codepoint));
    } else if (codepoint <= 0x7ffu) {
        output.push_back(static_cast<char>(0xc0u | (codepoint >> 6u)));
        output.push_back(static_cast<char>(0x80u | (codepoint & 0x3fu)));
    } else if (codepoint <= 0xffffu) {
        output.push_back(static_cast<char>(0xe0u | (codepoint >> 12u)));
        output.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3fu)));
        output.push_back(static_cast<char>(0x80u | (codepoint & 0x3fu)));
    } else {
        output.push_back(static_cast<char>(0xf0u | (codepoint >> 18u)));
        output.push_back(static_cast<char>(0x80u | ((codepoint >> 12u) & 0x3fu)));
        output.push_back(static_cast<char>(0x80u | ((codepoint >> 6u) & 0x3fu)));
        output.push_back(static_cast<char>(0x80u | (codepoint & 0x3fu)));
    }
}

bool parseHex4(std::string_view text, std::size_t& index, std::uint32_t& value) {
    if (index + 4u > text.size()) {
        return false;
    }
    value = 0;
    for (std::size_t offset = 0; offset < 4; ++offset) {
        const char c = text[index + offset];
        value <<= 4u;
        if (c >= '0' && c <= '9') {
            value |= static_cast<std::uint32_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            value |= static_cast<std::uint32_t>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            value |= static_cast<std::uint32_t>(c - 'A' + 10);
        } else {
            return false;
        }
    }
    index += 4;
    return true;
}

bool parseJsonString(std::string_view text, std::size_t& index, std::string& output,
                     std::string* error) {
    if (index >= text.size() || text[index] != '"') {
        if (error != nullptr) {
            *error = "expected a JSON string";
        }
        return false;
    }
    ++index;
    output.clear();
    while (index < text.size()) {
        const char c = text[index++];
        if (c == '"') {
            return true;
        }
        if (c != '\\') {
            output.push_back(c);
            continue;
        }
        if (index >= text.size()) {
            break;
        }
        const char escaped = text[index++];
        switch (escaped) {
        case '"':
        case '\\':
        case '/':
            output.push_back(escaped);
            break;
        case 'b':
            output.push_back('\b');
            break;
        case 'f':
            output.push_back('\f');
            break;
        case 'n':
            output.push_back('\n');
            break;
        case 'r':
            output.push_back('\r');
            break;
        case 't':
            output.push_back('\t');
            break;
        case 'u': {
            std::uint32_t codepoint = 0;
            if (!parseHex4(text, index, codepoint)) {
                if (error != nullptr) {
                    *error = "invalid JSON unicode escape";
                }
                return false;
            }
            if (codepoint >= 0xd800u && codepoint <= 0xdbffu && index + 6u <= text.size() &&
                text[index] == '\\' && text[index + 1u] == 'u') {
                index += 2;
                std::uint32_t low = 0;
                if (!parseHex4(text, index, low)) {
                    if (error != nullptr) {
                        *error = "invalid JSON surrogate escape";
                    }
                    return false;
                }
                if (low >= 0xdc00u && low <= 0xdfffu) {
                    codepoint = 0x10000u + ((codepoint - 0xd800u) << 10u) + (low - 0xdc00u);
                }
            }
            appendUtf8(output, codepoint);
            break;
        }
        default:
            if (error != nullptr) {
                *error = "invalid JSON escape";
            }
            return false;
        }
    }
    if (error != nullptr) {
        *error = "unterminated JSON string";
    }
    return false;
}

bool parseLocalization(std::string_view text, std::unordered_map<std::string, std::string>& output,
                       std::string* error) {
    std::size_t index = 0;
    trimJsonWhitespace(text, index);
    if (index >= text.size() || text[index] != '{') {
        if (error != nullptr) {
            *error = "localization JSON must be an object";
        }
        return false;
    }
    ++index;
    output.clear();
    for (;;) {
        trimJsonWhitespace(text, index);
        if (index < text.size() && text[index] == '}') {
            ++index;
            trimJsonWhitespace(text, index);
            if (index != text.size()) {
                if (error != nullptr) {
                    *error = "unexpected data after localization object";
                }
                return false;
            }
            return true;
        }
        std::string key;
        if (!parseJsonString(text, index, key, error)) {
            return false;
        }
        trimJsonWhitespace(text, index);
        if (index >= text.size() || text[index] != ':') {
            if (error != nullptr) {
                *error = "expected ':' in localization object";
            }
            return false;
        }
        ++index;
        trimJsonWhitespace(text, index);
        std::string value;
        if (!parseJsonString(text, index, value, error)) {
            return false;
        }
        output[std::move(key)] = std::move(value);
        trimJsonWhitespace(text, index);
        if (index < text.size() && text[index] == ',') {
            ++index;
            continue;
        }
        if (index >= text.size() || text[index] != '}') {
            if (error != nullptr) {
                *error = "expected ',' or '}' in localization object";
            }
            return false;
        }
    }
}

int toRmlModifiers(UiModifier modifiers) {
    int result = 0;
    if (hasModifier(modifiers, UiModifier::Ctrl)) {
        result |= Rml::Input::KM_CTRL;
    }
    if (hasModifier(modifiers, UiModifier::Shift)) {
        result |= Rml::Input::KM_SHIFT;
    }
    if (hasModifier(modifiers, UiModifier::Alt)) {
        result |= Rml::Input::KM_ALT;
    }
    if (hasModifier(modifiers, UiModifier::Meta)) {
        result |= Rml::Input::KM_META;
    }
    return result;
}

Rml::Input::KeyIdentifier toRmlKey(UiKey key) {
    switch (key) {
    case UiKey::Backspace:
        return Rml::Input::KI_BACK;
    case UiKey::Tab:
        return Rml::Input::KI_TAB;
    case UiKey::Return:
        return Rml::Input::KI_RETURN;
    case UiKey::Pause:
        return Rml::Input::KI_PAUSE;
    case UiKey::Escape:
        return Rml::Input::KI_ESCAPE;
    case UiKey::Space:
        return Rml::Input::KI_SPACE;
    case UiKey::PageUp:
        return Rml::Input::KI_PRIOR;
    case UiKey::PageDown:
        return Rml::Input::KI_NEXT;
    case UiKey::End:
        return Rml::Input::KI_END;
    case UiKey::Home:
        return Rml::Input::KI_HOME;
    case UiKey::Left:
        return Rml::Input::KI_LEFT;
    case UiKey::Up:
        return Rml::Input::KI_UP;
    case UiKey::Right:
        return Rml::Input::KI_RIGHT;
    case UiKey::Down:
        return Rml::Input::KI_DOWN;
    case UiKey::Insert:
        return Rml::Input::KI_INSERT;
    case UiKey::Delete:
        return Rml::Input::KI_DELETE;
    case UiKey::Num0:
        return Rml::Input::KI_0;
    case UiKey::Num1:
        return Rml::Input::KI_1;
    case UiKey::Num2:
        return Rml::Input::KI_2;
    case UiKey::Num3:
        return Rml::Input::KI_3;
    case UiKey::Num4:
        return Rml::Input::KI_4;
    case UiKey::Num5:
        return Rml::Input::KI_5;
    case UiKey::Num6:
        return Rml::Input::KI_6;
    case UiKey::Num7:
        return Rml::Input::KI_7;
    case UiKey::Num8:
        return Rml::Input::KI_8;
    case UiKey::Num9:
        return Rml::Input::KI_9;
    case UiKey::A:
        return Rml::Input::KI_A;
    case UiKey::B:
        return Rml::Input::KI_B;
    case UiKey::C:
        return Rml::Input::KI_C;
    case UiKey::D:
        return Rml::Input::KI_D;
    case UiKey::E:
        return Rml::Input::KI_E;
    case UiKey::F:
        return Rml::Input::KI_F;
    case UiKey::G:
        return Rml::Input::KI_G;
    case UiKey::H:
        return Rml::Input::KI_H;
    case UiKey::I:
        return Rml::Input::KI_I;
    case UiKey::J:
        return Rml::Input::KI_J;
    case UiKey::K:
        return Rml::Input::KI_K;
    case UiKey::L:
        return Rml::Input::KI_L;
    case UiKey::M:
        return Rml::Input::KI_M;
    case UiKey::N:
        return Rml::Input::KI_N;
    case UiKey::O:
        return Rml::Input::KI_O;
    case UiKey::P:
        return Rml::Input::KI_P;
    case UiKey::Q:
        return Rml::Input::KI_Q;
    case UiKey::R:
        return Rml::Input::KI_R;
    case UiKey::S:
        return Rml::Input::KI_S;
    case UiKey::T:
        return Rml::Input::KI_T;
    case UiKey::U:
        return Rml::Input::KI_U;
    case UiKey::V:
        return Rml::Input::KI_V;
    case UiKey::W:
        return Rml::Input::KI_W;
    case UiKey::X:
        return Rml::Input::KI_X;
    case UiKey::Y:
        return Rml::Input::KI_Y;
    case UiKey::Z:
        return Rml::Input::KI_Z;
    case UiKey::F1:
        return Rml::Input::KI_F1;
    case UiKey::F2:
        return Rml::Input::KI_F2;
    case UiKey::F3:
        return Rml::Input::KI_F3;
    case UiKey::F4:
        return Rml::Input::KI_F4;
    case UiKey::F5:
        return Rml::Input::KI_F5;
    case UiKey::F6:
        return Rml::Input::KI_F6;
    case UiKey::F7:
        return Rml::Input::KI_F7;
    case UiKey::F8:
        return Rml::Input::KI_F8;
    case UiKey::F9:
        return Rml::Input::KI_F9;
    case UiKey::F10:
        return Rml::Input::KI_F10;
    case UiKey::F11:
        return Rml::Input::KI_F11;
    case UiKey::F12:
        return Rml::Input::KI_F12;
    case UiKey::Unknown:
        break;
    }
    return Rml::Input::KI_UNKNOWN;
}

class UiFileInterface final : public Rml::FileInterface {
    struct OpenFile {
        std::unique_ptr<std::ifstream> stream;
#if defined(HBN_UI_HAS_ASSET)
        std::unique_ptr<hbn::asset::RawAssetReader> reader;
#endif
        std::uint64_t position = 0;
    };

  public:
    void setRoot(std::filesystem::path root) { root_ = std::move(root); }
    void setAssetService(hbn::asset::AssetService* service) noexcept { assetService_ = service; }

    Rml::FileHandle Open(const Rml::String& path) override {
        const std::filesystem::path requested(path);
#if defined(HBN_UI_HAS_ASSET)
        if (requested.is_relative() && assetService_ != nullptr) {
            auto reader = assetService_->openRaw(std::string_view(path.data(), path.size()));
            if (reader != nullptr && reader->valid()) {
                auto file = std::make_unique<OpenFile>();
                file->reader = std::move(reader);
                return reinterpret_cast<Rml::FileHandle>(file.release());
            }
        }
#endif
        std::filesystem::path resolved = requested;
        if (resolved.is_relative() && !root_.empty()) {
            resolved = root_ / resolved;
        }
        auto file = std::make_unique<OpenFile>();
        file->stream = std::make_unique<std::ifstream>(resolved, std::ios::binary);
        if (!file->stream->is_open()) {
            return 0;
        }
        return reinterpret_cast<Rml::FileHandle>(file.release());
    }

    void Close(Rml::FileHandle file) override {
        if (file != 0) {
            delete reinterpret_cast<OpenFile*>(file);
        }
    }

    std::size_t Read(void* buffer, std::size_t size, Rml::FileHandle file) override {
        if (file == 0) {
            return 0;
        }
        auto* open = reinterpret_cast<OpenFile*>(file);
        if (open->stream != nullptr) {
            open->stream->read(static_cast<char*>(buffer), static_cast<std::streamsize>(size));
            return static_cast<std::size_t>(open->stream->gcount());
        }
#if defined(HBN_UI_HAS_ASSET)
        if (open->reader != nullptr) {
            const std::uint64_t total = open->reader->size();
            if (open->position >= total) {
                return 0;
            }
            const std::size_t remaining = static_cast<std::size_t>(total - open->position);
            const std::size_t count = std::min(size, remaining);
            if (count == 0) {
                return 0;
            }
            std::string error;
            if (!open->reader->read(open->position,
                                    std::span<std::byte>(static_cast<std::byte*>(buffer), count),
                                    &error)) {
                return 0;
            }
            open->position += count;
            return count;
        }
#endif
        return 0;
    }

    bool Seek(Rml::FileHandle file, long offset, int origin) override {
        if (file == 0) {
            return false;
        }
        auto* open = reinterpret_cast<OpenFile*>(file);
        if (open->stream != nullptr) {
            open->stream->clear();
            std::ios_base::seekdir direction = std::ios_base::beg;
            if (origin == SEEK_CUR) {
                direction = std::ios_base::cur;
            } else if (origin == SEEK_END) {
                direction = std::ios_base::end;
            }
            open->stream->seekg(static_cast<std::streamoff>(offset), direction);
            return static_cast<bool>(*open->stream);
        }
#if defined(HBN_UI_HAS_ASSET)
        if (open->reader != nullptr) {
            std::int64_t base = 0;
            if (origin == SEEK_CUR) {
                base = static_cast<std::int64_t>(open->position);
            } else if (origin == SEEK_END) {
                base = static_cast<std::int64_t>(open->reader->size());
            }
            const std::int64_t target = base + static_cast<std::int64_t>(offset);
            const std::int64_t end = static_cast<std::int64_t>(open->reader->size());
            if (target < 0 || target > end) {
                return false;
            }
            open->position = static_cast<std::uint64_t>(target);
            return true;
        }
#endif
        return false;
    }

    std::size_t Tell(Rml::FileHandle file) override {
        if (file == 0) {
            return 0;
        }
        auto* open = reinterpret_cast<OpenFile*>(file);
        if (open->stream != nullptr) {
            const auto position = open->stream->tellg();
            return position < 0 ? 0 : static_cast<std::size_t>(position);
        }
#if defined(HBN_UI_HAS_ASSET)
        if (open->reader != nullptr) {
            return static_cast<std::size_t>(open->position);
        }
#endif
        return 0;
    }

  private:
    std::filesystem::path root_;
    hbn::asset::AssetService* assetService_ = nullptr;
};

struct UiGeometry {
    std::vector<hbn::render::UiVertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct UiCompiledFilter {
    enum class Kind { Opacity, ColorMatrix, Blur, DropShadow, MaskImage };
    Kind kind = Kind::Opacity;
    float opacity = 1.0f;
    float sigma = 0.0f;
    std::array<float, 2> offset{};
    std::array<float, 4> color{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<float, 16> matrixRows{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                     0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    hbn::render::UiTextureId maskTexture = 0;
};

std::array<float, 16> filterMatrixRows(const Rml::Matrix4f& matrix) {
    std::array<float, 16> rows{};
    const float* data = matrix.data();
    if constexpr (std::is_same_v<Rml::Matrix4f, Rml::RowMajorMatrix4f>) {
        std::copy(data, data + rows.size(), rows.begin());
    } else {
        for (std::size_t row = 0; row < 4; ++row) {
            for (std::size_t column = 0; column < 4; ++column) {
                rows[row * 4 + column] = data[column * 4 + row];
            }
        }
    }
    return rows;
}

class UiRenderInterface final : public Rml::RenderInterface {
  public:
    void setTarget(hbn::render::UiRenderer* target) { target_ = target; }
    hbn::render::UiRenderer* target() const { return target_; }

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> indices) override {
        if (vertices.empty() || indices.empty()) {
            return 0;
        }
        auto geometry = std::make_unique<UiGeometry>();
        geometry->vertices.reserve(vertices.size());
        for (const Rml::Vertex& vertex : vertices) {
            const std::uint8_t alpha = vertex.colour.alpha;
            std::uint32_t red = vertex.colour.red;
            std::uint32_t green = vertex.colour.green;
            std::uint32_t blue = vertex.colour.blue;
            if (alpha > 0) {
                red = std::min<std::uint32_t>(255, red * 255u / alpha);
                green = std::min<std::uint32_t>(255, green * 255u / alpha);
                blue = std::min<std::uint32_t>(255, blue * 255u / alpha);
            } else {
                red = green = blue = 0;
            }
            geometry->vertices.push_back(hbn::render::UiVertex{
                vertex.position.x, vertex.position.y, vertex.tex_coord.x, vertex.tex_coord.y,
                static_cast<std::uint32_t>(red) | (static_cast<std::uint32_t>(green) << 8u) |
                    (static_cast<std::uint32_t>(blue) << 16u) |
                    (static_cast<std::uint32_t>(alpha) << 24u)});
        }
        geometry->indices.reserve(indices.size());
        for (const int index : indices) {
            if (index < 0) {
                return 0;
            }
            geometry->indices.push_back(static_cast<std::uint32_t>(index));
        }
        return reinterpret_cast<Rml::CompiledGeometryHandle>(geometry.release());
    }

    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override {
        if (target_ == nullptr || geometry == 0) {
            return;
        }
        const auto* value = reinterpret_cast<const UiGeometry*>(geometry);
        target_->draw(value->vertices, value->indices,
                      static_cast<hbn::render::UiTextureId>(texture), translation.x, translation.y,
                      hasTransform_ ? &transform_ : nullptr);
    }

    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override {
        delete reinterpret_cast<UiGeometry*>(geometry);
    }

    Rml::TextureHandle LoadTexture(Rml::Vector2i& dimensions, const Rml::String& source) override {
        if (target_ == nullptr) {
            return 0;
        }
        Rml::FileInterface* files = Rml::GetFileInterface();
        if (files == nullptr) {
            return 0;
        }
        const Rml::FileHandle file = files->Open(source);
        if (file == 0) {
            HBN_LOG_WARN(kCategory) << "failed to open UI texture: " << source;
            return 0;
        }
        if (!files->Seek(file, 0, SEEK_END)) {
            files->Close(file);
            return 0;
        }
        const std::size_t length = files->Tell(file);
        if (length == 0 || length > 64u * 1024u * 1024u || !files->Seek(file, 0, SEEK_SET)) {
            files->Close(file);
            return 0;
        }
        std::vector<std::uint8_t> encoded(length);
        const std::size_t read = files->Read(encoded.data(), encoded.size(), file);
        files->Close(file);
        if (read != encoded.size()) {
            return 0;
        }

        std::uint16_t width = 0;
        std::uint16_t height = 0;
        const hbn::render::UiTextureId texture =
            target_->createTextureFromEncoded(encoded, width, height);
        if (texture == 0) {
            HBN_LOG_WARN(kCategory) << "failed to decode UI texture: " << source;
            return 0;
        }
        dimensions = Rml::Vector2i(width, height);
        return static_cast<Rml::TextureHandle>(texture);
    }

    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source,
                                       Rml::Vector2i dimensions) override {
        if (target_ == nullptr || dimensions.x <= 0 || dimensions.y <= 0 || source.empty()) {
            return 0;
        }
        const hbn::render::UiTextureId texture = target_->createTexture(
            std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(source.data()),
                                          source.size()),
            static_cast<std::uint16_t>(dimensions.x), static_cast<std::uint16_t>(dimensions.y));
        return static_cast<Rml::TextureHandle>(texture);
    }

    void ReleaseTexture(Rml::TextureHandle texture) override {
        if (target_ != nullptr) {
            target_->destroyTexture(static_cast<hbn::render::UiTextureId>(texture));
        }
    }

    void EnableScissorRegion(bool enable) override { scissorEnabled_ = enable; }
    void SetScissorRegion(Rml::Rectanglei region) override {
        scissor_ = {region.Left(), region.Top(), region.Width(), region.Height(), scissorEnabled_};
        if (target_ != nullptr) {
            target_->setScissor(scissor_);
        }
    }

    void SetTransform(const Rml::Matrix4f* transform) override {
        hasTransform_ = transform != nullptr;
        if (transform != nullptr) {
            std::copy(transform->data(), transform->data() + transform_.matrix.size(),
                      transform_.matrix.begin());
        }
    }

    Rml::LayerHandle PushLayer() override {
        if (target_ == nullptr) {
            return 0;
        }
        return static_cast<Rml::LayerHandle>(target_->pushLayer());
    }

    void CompositeLayers(Rml::LayerHandle source, Rml::LayerHandle destination,
                         Rml::BlendMode blendMode,
                         Rml::Span<const Rml::CompiledFilterHandle> filters) override {
        if (target_ == nullptr) {
            return;
        }
        std::vector<hbn::render::UiFilter> converted;
        converted.reserve(filters.size());
        for (const Rml::CompiledFilterHandle handle : filters) {
            const auto* filter = reinterpret_cast<const UiCompiledFilter*>(handle);
            if (filter == nullptr) {
                continue;
            }
            hbn::render::UiFilter value;
            switch (filter->kind) {
            case UiCompiledFilter::Kind::Opacity:
                value.kind = hbn::render::UiFilterKind::Opacity;
                value.opacity = filter->opacity;
                break;
            case UiCompiledFilter::Kind::ColorMatrix:
                value.kind = hbn::render::UiFilterKind::ColorMatrix;
                value.matrixRows = filter->matrixRows;
                break;
            case UiCompiledFilter::Kind::Blur:
                value.kind = hbn::render::UiFilterKind::Blur;
                value.sigma = filter->sigma;
                break;
            case UiCompiledFilter::Kind::DropShadow:
                value.kind = hbn::render::UiFilterKind::DropShadow;
                value.sigma = filter->sigma;
                value.offset = filter->offset;
                value.color = filter->color;
                break;
            case UiCompiledFilter::Kind::MaskImage:
                value.kind = hbn::render::UiFilterKind::MaskImage;
                value.maskTexture = filter->maskTexture;
                break;
            }
            converted.push_back(value);
        }
        target_->compositeLayers(static_cast<hbn::render::UiLayerId>(source),
                                 static_cast<hbn::render::UiLayerId>(destination),
                                 blendMode == Rml::BlendMode::Replace, converted);
    }

    void PopLayer() override {
        if (target_ != nullptr) {
            target_->popLayer();
        }
    }

    Rml::CompiledFilterHandle CompileFilter(const Rml::String& name,
                                            const Rml::Dictionary& parameters) override {
        UiCompiledFilter filter;
        if (name == "opacity") {
            filter.kind = UiCompiledFilter::Kind::Opacity;
            filter.opacity = Rml::Get(parameters, "value", 1.0f);
            return reinterpret_cast<Rml::CompiledFilterHandle>(new UiCompiledFilter(filter));
        }
        if (name == "blur") {
            filter.kind = UiCompiledFilter::Kind::Blur;
            filter.sigma = Rml::Get(parameters, "sigma", 1.0f);
            return reinterpret_cast<Rml::CompiledFilterHandle>(new UiCompiledFilter(filter));
        }
        if (name == "drop-shadow") {
            filter.kind = UiCompiledFilter::Kind::DropShadow;
            filter.sigma = Rml::Get(parameters, "sigma", 0.0f);
            const Rml::Vector2f offset = Rml::Get(parameters, "offset", Rml::Vector2f(0.0f));
            filter.offset = {offset.x, offset.y};
            const Rml::ColourbPremultiplied color =
                Rml::Get(parameters, "color", Rml::Colourb()).ToPremultiplied();
            filter.color = {
                static_cast<float>(color.red) / 255.0f, static_cast<float>(color.green) / 255.0f,
                static_cast<float>(color.blue) / 255.0f, static_cast<float>(color.alpha) / 255.0f};
            return reinterpret_cast<Rml::CompiledFilterHandle>(new UiCompiledFilter(filter));
        }

        Rml::Matrix4f matrix;
        bool matrixFilter = true;
        if (name == "brightness") {
            const float value = Rml::Get(parameters, "value", 1.0f);
            matrix = Rml::Matrix4f::Diag(value, value, value, 1.0f);
        } else if (name == "contrast") {
            const float value = Rml::Get(parameters, "value", 1.0f);
            const float grayness = 0.5f - 0.5f * value;
            matrix = Rml::Matrix4f::Diag(value, value, value, 1.0f);
            matrix.SetColumn(3, Rml::Vector4f(grayness, grayness, grayness, 1.0f));
        } else if (name == "invert") {
            const float value = Rml::Math::Clamp(Rml::Get(parameters, "value", 1.0f), 0.0f, 1.0f);
            const float inverted = 1.0f - 2.0f * value;
            matrix = Rml::Matrix4f::Diag(inverted, inverted, inverted, 1.0f);
            matrix.SetColumn(3, Rml::Vector4f(value, value, value, 1.0f));
        } else if (name == "grayscale") {
            const float value = Rml::Get(parameters, "value", 1.0f);
            const float revValue = 1.0f - value;
            const Rml::Vector3f gray = value * Rml::Vector3f(0.2126f, 0.7152f, 0.0722f);
            matrix = Rml::Matrix4f::FromRows({gray.x + revValue, gray.y, gray.z, 0.0f},
                                             {gray.x, gray.y + revValue, gray.z, 0.0f},
                                             {gray.x, gray.y, gray.z + revValue, 0.0f},
                                             {0.0f, 0.0f, 0.0f, 1.0f});
        } else if (name == "sepia") {
            const float value = Rml::Get(parameters, "value", 1.0f);
            const float revValue = 1.0f - value;
            const Rml::Vector3f redMix = value * Rml::Vector3f(0.393f, 0.769f, 0.189f);
            const Rml::Vector3f greenMix = value * Rml::Vector3f(0.349f, 0.686f, 0.168f);
            const Rml::Vector3f blueMix = value * Rml::Vector3f(0.272f, 0.534f, 0.131f);
            matrix = Rml::Matrix4f::FromRows({redMix.x + revValue, redMix.y, redMix.z, 0.0f},
                                             {greenMix.x, greenMix.y + revValue, greenMix.z, 0.0f},
                                             {blueMix.x, blueMix.y, blueMix.z + revValue, 0.0f},
                                             {0.0f, 0.0f, 0.0f, 1.0f});
        } else if (name == "saturate") {
            const float value = Rml::Get(parameters, "value", 1.0f);
            matrix = Rml::Matrix4f::FromRows(
                {0.213f + 0.787f * value, 0.715f - 0.715f * value, 0.072f - 0.072f * value, 0.0f},
                {0.213f - 0.213f * value, 0.715f + 0.285f * value, 0.072f - 0.072f * value, 0.0f},
                {0.213f - 0.213f * value, 0.715f - 0.715f * value, 0.072f + 0.928f * value, 0.0f},
                {0.0f, 0.0f, 0.0f, 1.0f});
        } else if (name == "hue-rotate") {
            const float value = Rml::Get(parameters, "value", 1.0f);
            const float s = Rml::Math::Sin(value);
            const float c = Rml::Math::Cos(value);
            matrix = Rml::Matrix4f::FromRows(
                {0.213f + 0.787f * c - 0.213f * s, 0.715f - 0.715f * c - 0.715f * s,
                 0.072f - 0.072f * c + 0.928f * s, 0.0f},
                {0.213f - 0.213f * c + 0.143f * s, 0.715f + 0.285f * c + 0.140f * s,
                 0.072f - 0.072f * c - 0.283f * s, 0.0f},
                {0.213f - 0.213f * c - 0.787f * s, 0.715f - 0.715f * c + 0.715f * s,
                 0.072f + 0.928f * c + 0.072f * s, 0.0f},
                {0.0f, 0.0f, 0.0f, 1.0f});
        } else {
            matrixFilter = false;
        }
        if (!matrixFilter) {
            return 0;
        }
        filter.kind = UiCompiledFilter::Kind::ColorMatrix;
        filter.matrixRows = filterMatrixRows(matrix);
        return reinterpret_cast<Rml::CompiledFilterHandle>(new UiCompiledFilter(filter));
    }

    void ReleaseFilter(Rml::CompiledFilterHandle filter) override {
        auto* value = reinterpret_cast<UiCompiledFilter*>(filter);
        if (value != nullptr && value->kind == UiCompiledFilter::Kind::MaskImage &&
            value->maskTexture != 0 && target_ != nullptr) {
            target_->destroyTexture(value->maskTexture);
        }
        delete value;
    }

    Rml::TextureHandle SaveLayerAsTexture() override {
        if (target_ == nullptr) {
            return 0;
        }
        return static_cast<Rml::TextureHandle>(target_->saveLayerAsTexture());
    }

    Rml::CompiledFilterHandle SaveLayerAsMaskImage() override {
        if (target_ == nullptr) {
            return 0;
        }
        const hbn::render::UiTextureId texture = target_->saveLayerAsMaskImage();
        if (texture == 0) {
            return 0;
        }
        UiCompiledFilter filter;
        filter.kind = UiCompiledFilter::Kind::MaskImage;
        filter.maskTexture = texture;
        return reinterpret_cast<Rml::CompiledFilterHandle>(new UiCompiledFilter(filter));
    }

    void EnableClipMask(bool enable) override {
        if (target_ != nullptr) {
            target_->setClipMask(enable);
        }
    }

    void RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry,
                          Rml::Vector2f translation) override {
        if (target_ == nullptr || geometry == 0) {
            return;
        }
        const auto* value = reinterpret_cast<const UiGeometry*>(geometry);
        hbn::render::UiClipMaskOperation converted = hbn::render::UiClipMaskOperation::Set;
        if (operation == Rml::ClipMaskOperation::SetInverse) {
            converted = hbn::render::UiClipMaskOperation::SetInverse;
        } else if (operation == Rml::ClipMaskOperation::Intersect) {
            converted = hbn::render::UiClipMaskOperation::Intersect;
        }
        target_->drawClipMask(value->vertices, value->indices, translation.x, translation.y,
                              hasTransform_ ? &transform_ : nullptr, converted);
    }

  private:
    hbn::render::UiRenderer* target_ = nullptr;
    hbn::render::UiScissor scissor_{};
    hbn::render::UiTransform transform_;
    bool scissorEnabled_ = false;
    bool hasTransform_ = false;
};

class UiSystemInterface final : public Rml::SystemInterface {
  public:
    double now = 0.0;

    double GetElapsedTime() override { return now; }

    bool LogMessage(Rml::Log::Type type, const Rml::String& message) override {
        switch (type) {
        case Rml::Log::LT_ERROR:
            HBN_LOG_ERROR(kCategory) << message;
            return true;
        case Rml::Log::LT_ASSERT:
            HBN_LOG_ERROR(kCategory) << "assert: " << message;
            return true;
        case Rml::Log::LT_WARNING:
            HBN_LOG_WARN(kCategory) << message;
            return true;
        default:
            HBN_LOG_DEBUG(kCategory) << message;
            return true;
        }
    }

    void GetClipboardText(Rml::String& text) override { text.clear(); }
    void SetClipboardText(const Rml::String& text) override { (void)text; }
    void SetMouseCursor(const Rml::String& cursor) override { lastCursor = cursor; }

    Rml::String lastCursor;
};

bool rmlInitialized = false;

class UiClickListener final : public Rml::EventListener {
  public:
    explicit UiClickListener(std::function<void()> callback) : callback_(std::move(callback)) {}

    void ProcessEvent(Rml::Event& event) override {
        if (event.GetType() == "click" && callback_) {
            callback_();
        }
    }

  private:
    std::function<void()> callback_;
};

class UiClickDelegatedListener final : public Rml::EventListener {
  public:
    UiClickDelegatedListener(Rml::Element* container, std::function<void(std::string)> callback)
        : container_(container), callback_(std::move(callback)) {}

    void ProcessEvent(Rml::Event& event) override {
        if (event.GetType() != "click" || container_ == nullptr || !callback_) {
            return;
        }
        Rml::Element* element = event.GetTargetElement();
        while (element != nullptr && element != container_) {
            const Rml::String& id = element->GetId();
            if (!id.empty()) {
                callback_(std::string(id));
                return;
            }
            element = element->GetParentNode();
        }
    }

  private:
    Rml::Element* container_ = nullptr;
    std::function<void(std::string)> callback_;
};

class UiValueChangedListener final : public Rml::EventListener {
  public:
    explicit UiValueChangedListener(std::function<void(std::string)> callback)
        : callback_(std::move(callback)) {}

    void ProcessEvent(Rml::Event& event) override {
        if (event.GetType() != "change" || !callback_) {
            return;
        }
        auto* control = dynamic_cast<Rml::ElementFormControl*>(event.GetTargetElement());
        if (control == nullptr) {
            return;
        }
        const Rml::String& value = control->GetValue();
        callback_(std::string(value.c_str(), value.size()));
    }

  private:
    std::function<void(std::string)> callback_;
};

#endif

} // namespace

struct UiLoadedDocument {
    UiDocumentHandle handle = 0;
    void* document = nullptr;
    bool fromMemory = false;
    bool show = true;
    std::string path;
    std::string rml;
    std::string source;
};

struct UiService::Impl {
    bool initialized = false;
    UiConfig config;
    std::uint16_t width = 1280;
    std::uint16_t height = 720;
    double elapsed = 0.0;
    UiDocumentHandle nextDocument = 1;
    std::unordered_map<std::string, std::string> strings;
    mutable std::unordered_set<std::string> missingStrings;
    hbn::l10n::LocalizationService* localization = nullptr;
    hbn::asset::AssetService* assetService = nullptr;
    std::vector<UiLoadedDocument> documents;
    std::vector<std::string> loadedFonts;
    hbn::InputService* input = nullptr;
    std::array<bool, kUiKeyCount> lastKeys{};
    std::uint8_t lastButtons = 0;
    float lastPointerX = 0.0f;
    float lastPointerY = 0.0f;
    float lastWheelX = 0.0f;
    float lastWheelY = 0.0f;
    bool pointerActive = false;
    bool pointerCapture = false;
    bool keyboardCapture = false;
    bool textCapture = false;

#if defined(HBN_HAS_RMLUI)
    std::unique_ptr<UiFileInterface> files;
    std::unique_ptr<UiSystemInterface> system;
    std::unique_ptr<UiRenderInterface> renderer;
    Rml::Context* context = nullptr;
    Rml::DataModelConstructor dataModel;
    Rml::DataModelHandle dataModelHandle;
    std::unordered_map<std::string, std::string> dataValues;
    std::vector<std::unique_ptr<Rml::EventListener>> eventListeners;
    struct EventSubscription {
        int id = 0;
        UiDocumentHandle document = 0;
        Rml::Element* element = nullptr;
        std::string event;
        std::unique_ptr<Rml::EventListener> listener;
    };
    std::vector<EventSubscription> eventSubscriptions;
    hbn::render::RenderDevice* renderDevice = nullptr;
    hbn::render::UiRenderer* uiRenderer = nullptr;

    UiModifier frameModifiers(const hbn::InputUiFrame& frame) const {
        UiModifier modifiers = UiModifier::None;
        if (frame.keys[0x10]) {
            modifiers = modifiers | UiModifier::Shift;
        }
        if (frame.keys[0x11]) {
            modifiers = modifiers | UiModifier::Ctrl;
        }
        if (frame.keys[0x12]) {
            modifiers = modifiers | UiModifier::Alt;
        }
        if (frame.keys[0x5B]) {
            modifiers = modifiers | UiModifier::Meta;
        }
        return modifiers;
    }

    void detachInput() {
        if (input == nullptr) {
            return;
        }
        releaseFrameInput();
        input->setUiCapture(false, false, false);
        input = nullptr;
    }

    void releaseFrameInput() {
        if (context == nullptr) {
            return;
        }
        for (std::size_t index = 0; index < lastKeys.size(); ++index) {
            if (!lastKeys[index]) {
                continue;
            }
            dispatchKey(static_cast<UiKey>(index), false, UiModifier::None);
            lastKeys[index] = false;
        }
        if (lastButtons != 0) {
            for (std::uint8_t button = 0; button < 3; ++button) {
                if ((lastButtons & (1u << button)) != 0) {
                    dispatchButton(button, false, UiModifier::None);
                }
            }
            lastButtons = 0;
        }
        if (pointerActive) {
            UiInputEvent leave;
            leave.type = UiInputType::PointerLeave;
            dispatchInput(leave);
            pointerActive = false;
        }
        lastWheelX = 0.0f;
        lastWheelY = 0.0f;
        pointerCapture = false;
        keyboardCapture = false;
        textCapture = false;
        if (input != nullptr) {
            input->setUiCapture(false, false, false);
        }
    }

    bool dispatchInput(const UiInputEvent& event) {
        switch (event.type) {
        case UiInputType::PointerMove:
            return !context->ProcessMouseMove(static_cast<int>(event.x), static_cast<int>(event.y),
                                              toRmlModifiers(event.modifiers));
        case UiInputType::PointerDown:
            return !context->ProcessMouseButtonDown(event.button, toRmlModifiers(event.modifiers));
        case UiInputType::PointerUp:
            return !context->ProcessMouseButtonUp(event.button, toRmlModifiers(event.modifiers));
        case UiInputType::PointerWheel:
            return !context->ProcessMouseWheel(Rml::Vector2f{event.wheelX, event.wheelY},
                                               toRmlModifiers(event.modifiers));
        case UiInputType::PointerLeave:
            return !context->ProcessMouseLeave();
        case UiInputType::KeyDown:
            return !context->ProcessKeyDown(toRmlKey(event.key), toRmlModifiers(event.modifiers));
        case UiInputType::KeyUp:
            return !context->ProcessKeyUp(toRmlKey(event.key), toRmlModifiers(event.modifiers));
        case UiInputType::Text:
            return !context->ProcessTextInput(Rml::Character(event.text));
        }
        return false;
    }

    bool dispatchKey(UiKey key, bool down, UiModifier modifiers) {
        UiInputEvent event;
        event.type = down ? UiInputType::KeyDown : UiInputType::KeyUp;
        event.key = key;
        event.modifiers = modifiers;
        return dispatchInput(event);
    }

    bool dispatchButton(std::uint8_t button, bool down, UiModifier modifiers) {
        UiInputEvent event;
        event.type = down ? UiInputType::PointerDown : UiInputType::PointerUp;
        event.button = button;
        event.modifiers = modifiers;
        return dispatchInput(event);
    }

    bool isPointerOverUi() const {
        if (context == nullptr) {
            return false;
        }
        Rml::Element* hover = context->GetHoverElement();
        return hover != nullptr && hover != context->GetRootElement();
    }

    bool isTextInputFocused() const {
        if (context == nullptr) {
            return false;
        }
        const Rml::Element* focus = context->GetFocusElement();
        if (focus == nullptr) {
            return false;
        }
        if (dynamic_cast<const Rml::ElementFormControlTextArea*>(focus) != nullptr) {
            return true;
        }
        if (const auto* control = dynamic_cast<const Rml::ElementFormControlInput*>(focus)) {
            const Rml::String type = control->GetAttribute<Rml::String>("type", "text");
            return type == "text" || type == "password" || type == "search" || type == "email" ||
                   type == "url" || type == "tel" || type == "number";
        }
        return false;
    }

    bool dispatchFrame(const hbn::InputUiFrame& frame) {
        if (context == nullptr || !frame.available) {
            releaseFrameInput();
            return false;
        }

        bool pointerConsumed = false;
        bool keyConsumed = false;
        bool textConsumed = false;
        const UiModifier modifiers = frameModifiers(frame);

        if (!frame.pointerAvailable) {
            for (std::uint8_t button = 0; button < 3; ++button) {
                const std::uint8_t bit = static_cast<std::uint8_t>(1u << button);
                if ((lastButtons & bit) != 0) {
                    pointerConsumed |= dispatchButton(button, false, modifiers);
                }
            }
            lastButtons = 0;
            if (pointerActive) {
                UiInputEvent leave;
                leave.type = UiInputType::PointerLeave;
                pointerConsumed |= dispatchInput(leave);
            }
            pointerActive = false;
            lastWheelX = 0.0f;
            lastWheelY = 0.0f;
        } else {
            const bool moved =
                !pointerActive || frame.pointerX != lastPointerX || frame.pointerY != lastPointerY;
            if (moved || frame.buttons != lastButtons) {
                UiInputEvent move;
                move.type = UiInputType::PointerMove;
                move.x = frame.pointerX;
                move.y = frame.pointerY;
                move.modifiers = modifiers;
                pointerConsumed |= dispatchInput(move);
                pointerActive = true;
            }
            lastPointerX = frame.pointerX;
            lastPointerY = frame.pointerY;

            for (std::uint8_t button = 0; button < 3; ++button) {
                const std::uint8_t bit = static_cast<std::uint8_t>(1u << button);
                const bool down = (frame.buttons & bit) != 0;
                const bool wasDown = (lastButtons & bit) != 0;
                if (down != wasDown) {
                    pointerConsumed |= dispatchButton(button, down, modifiers);
                }
            }
            lastButtons = frame.buttons;

            if (frame.wheelX != lastWheelX || frame.wheelY != lastWheelY) {
                if (frame.wheelX != 0.0f || frame.wheelY != 0.0f) {
                    UiInputEvent wheel;
                    wheel.type = UiInputType::PointerWheel;
                    wheel.wheelX = frame.wheelX;
                    wheel.wheelY = -frame.wheelY;
                    wheel.modifiers = modifiers;
                    pointerConsumed |= dispatchInput(wheel);
                }
                lastWheelX = frame.wheelX;
                lastWheelY = frame.wheelY;
            }
        }

        for (std::size_t index = 0; index < frame.keys.size(); ++index) {
            if (frame.keys[index] == lastKeys[index]) {
                continue;
            }
            const auto key = static_cast<UiKey>(index);
            keyConsumed |= dispatchKey(key, frame.keys[index], modifiers);
            lastKeys[index] = frame.keys[index];
        }

        for (const char32_t character : frame.text) {
            UiInputEvent text;
            text.type = UiInputType::Text;
            text.text = character;
            textConsumed |= dispatchInput(text);
        }

        const bool textFocused = isTextInputFocused();
        pointerCapture = pointerConsumed || isPointerOverUi();
        keyboardCapture = keyConsumed || textFocused;
        textCapture = textConsumed || textFocused;
        if (input != nullptr) {
            input->setUiCapture(pointerCapture, keyboardCapture, textCapture);
        }
        return pointerConsumed || keyConsumed || textConsumed;
    }

    void renderFrame(std::uint16_t frameWidth, std::uint16_t frameHeight) {
        HBN_PROFILE_SCOPE("UiService::render", hbn::profile::ProfileCategory::UI);
        if (context == nullptr || uiRenderer == nullptr) {
            return;
        }
        uiRenderer->beginFrame(frameWidth, frameHeight);
        context->Render();
        uiRenderer->endFrame();
    }

    UiLoadedDocument* findRecord(const UiDocumentHandle handle) {
        for (UiLoadedDocument& entry : documents) {
            if (entry.handle == handle) {
                return &entry;
            }
        }
        return nullptr;
    }

    const UiLoadedDocument* findRecord(const UiDocumentHandle handle) const {
        for (const UiLoadedDocument& entry : documents) {
            if (entry.handle == handle) {
                return &entry;
            }
        }
        return nullptr;
    }

    Rml::ElementDocument* findDocument(const UiDocumentHandle handle) const {
        const UiLoadedDocument* record = findRecord(handle);
        return record == nullptr ? nullptr : static_cast<Rml::ElementDocument*>(record->document);
    }
#endif

    bool loadFontFile(std::string_view path, std::string_view family, bool fallbackFace) {
#if defined(HBN_HAS_RMLUI)
        if (path.empty()) {
            return false;
        }
        const Rml::String rmlPath(path.data(), path.size());
        const bool loaded =
            family.empty() ? Rml::LoadFontFace(rmlPath, fallbackFace)
                           : Rml::LoadFontFace(rmlPath, Rml::String(family.data(), family.size()),
                                               Rml::Style::FontStyle::Normal,
                                               Rml::Style::FontWeight::Normal, fallbackFace);
        if (loaded) {
            const std::string key(path);
            if (std::find(loadedFonts.begin(), loadedFonts.end(), key) == loadedFonts.end()) {
                loadedFonts.push_back(key);
            }
        }
        return loaded;
#else
        (void)path;
        (void)family;
        (void)fallbackFace;
        return false;
#endif
    }

    bool canAutoLocalize() const noexcept {
        if (!strings.empty()) {
            return true;
        }
#if defined(HBN_UI_HAS_L10N)
        if (localization != nullptr) {
            for (const std::string& locale : localization->fallbackChain()) {
                if (localization->table(locale) != nullptr) {
                    return true;
                }
            }
        }
#endif
        return false;
    }

    bool fail(std::string* error, std::string message) {
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    }

    bool initialize(const UiConfig& value, std::string* error) {
        shutdown();
        config = value;
        width = config.width > 0 ? config.width : 1280;
        height = config.height > 0 ? config.height : 720;

#if !defined(HBN_HAS_RMLUI)
        (void)error;
        return fail(error, "RmlUi is unavailable");
#else
        if (rmlInitialized) {
            return fail(error, "RmlUi is already initialized by another UiService");
        }

        files = std::make_unique<UiFileInterface>();
        files->setRoot(config.root);
        files->setAssetService(assetService);
        system = std::make_unique<UiSystemInterface>();
        renderer = std::make_unique<UiRenderInterface>();
        Rml::SetFileInterface(files.get());
        Rml::SetSystemInterface(system.get());
        Rml::SetRenderInterface(renderer.get());
        if (!Rml::Initialise()) {
            Rml::SetFileInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
            Rml::SetRenderInterface(nullptr);
            files.reset();
            system.reset();
            renderer.reset();
            return fail(error, "RmlUi initialization failed");
        }
        rmlInitialized = true;

        loadedFonts.clear();
        if (!config.font.empty() && !loadFontFile(config.font, config.fontFamily, true)) {
            HBN_LOG_WARN(kCategory) << "failed to load UI font: " << config.font;
        }
        if (!config.fallbackFont.empty() &&
            !loadFontFile(config.fallbackFont, config.fallbackFamily, true)) {
            HBN_LOG_WARN(kCategory) << "failed to load UI fallback font: " << config.fallbackFont;
        }
        for (const std::string& path : config.fonts) {
            if (!path.empty() && !loadFontFile(path, {}, true)) {
                HBN_LOG_WARN(kCategory) << "failed to load UI font list entry: " << path;
            }
        }

        context = Rml::CreateContext("hbn.ui", Rml::Vector2i(width, height));
        if (context == nullptr) {
            Rml::Shutdown();
            rmlInitialized = false;
            Rml::SetFileInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
            Rml::SetRenderInterface(nullptr);
            files.reset();
            system.reset();
            renderer.reset();
            return fail(error, "RmlUi context creation failed");
        }
        dataModel = context->CreateDataModel("hbn");
        if (!dataModel) {
            Rml::RemoveContext("hbn.ui");
            context = nullptr;
            Rml::Shutdown();
            rmlInitialized = false;
            Rml::SetFileInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
            Rml::SetRenderInterface(nullptr);
            files.reset();
            system.reset();
            renderer.reset();
            return fail(error, "RmlUi data model creation failed");
        }
        dataModelHandle = dataModel.GetModelHandle();
        context->SetDensityIndependentPixelRatio(std::max(config.scale, 0.01f));
        initialized = true;
        if (error != nullptr) {
            error->clear();
        }
        return true;
#endif
    }

    void detachRenderDevice() {
#if defined(HBN_HAS_RMLUI)
        if (renderer != nullptr) {
            renderer->setTarget(nullptr);
        }
        if (renderDevice != nullptr) {
            renderDevice->setOverlayCallback({});
        }
        renderDevice = nullptr;
        uiRenderer = nullptr;
#endif
    }

    void shutdown() {
#if defined(HBN_HAS_RMLUI)
        detachInput();
        documents.clear();
        dataValues.clear();
        dataModelHandle = {};
        dataModel = {};
        if (context != nullptr) {
            Rml::RemoveContext("hbn.ui");
            context = nullptr;
        }
        if (rmlInitialized) {
            if (renderer != nullptr) {
                Rml::ReleaseTextures(renderer.get());
            }
            Rml::Shutdown();
            rmlInitialized = false;
            Rml::SetFileInterface(nullptr);
            Rml::SetSystemInterface(nullptr);
            Rml::SetRenderInterface(nullptr);
        }
        eventListeners.clear();
        eventSubscriptions.clear();
        detachRenderDevice();
        files.reset();
        system.reset();
        renderer.reset();
#else
        detachRenderDevice();
        documents.clear();
#endif
        strings.clear();
        missingStrings.clear();
        loadedFonts.clear();
        localization = nullptr;
        assetService = nullptr;
        nextDocument = 1;
        elapsed = 0.0;
        initialized = false;
    }
};

UiService::UiService() : impl_(std::make_unique<Impl>()) {}

UiService::~UiService() { shutdown(); }

bool UiService::initialize(const UiConfig& config, std::string* error) {
    return impl_->initialize(config, error);
}

void UiService::shutdown() { impl_->shutdown(); }

bool UiService::initialized() const noexcept { return impl_->initialized; }

bool UiService::attachRenderDevice(hbn::render::RenderDevice& device, std::string* error) {
#if !defined(HBN_HAS_RMLUI)
    (void)device;
    impl_->fail(error, "RmlUi is unavailable");
    return false;
#else
    if (!impl_->initialized || impl_->context == nullptr) {
        impl_->fail(error, "UiService is not initialized");
        return false;
    }
    if (!device.initialized() || !device.uiRenderer().initialized()) {
        impl_->fail(error, "RenderDevice UI renderer is unavailable");
        return false;
    }
    impl_->detachRenderDevice();
    impl_->renderDevice = &device;
    impl_->uiRenderer = &device.uiRenderer();
    impl_->renderer->setTarget(impl_->uiRenderer);
    device.setOverlayCallback(
        [this](std::uint16_t width, std::uint16_t height) { impl_->renderFrame(width, height); });
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

void UiService::detachRenderDevice() { impl_->detachRenderDevice(); }

UiDocumentHandle UiService::latestDocument() const noexcept {
    return impl_->documents.empty() ? 0 : impl_->documents.back().handle;
}

UiDocumentHandle UiService::findDocument(std::string_view path) const noexcept {
    if (path.empty()) {
        return 0;
    }
    for (const UiLoadedDocument& entry : impl_->documents) {
        if (entry.fromMemory ? entry.source == path : entry.path == path) {
            return entry.handle;
        }
    }
    return 0;
}

bool UiService::documentExists(UiDocumentHandle document) const noexcept {
    return impl_->findRecord(document) != nullptr;
}

bool UiService::documentVisible(UiDocumentHandle document, bool& visible) const noexcept {
    const UiLoadedDocument* record = impl_->findRecord(document);
    if (record == nullptr) {
        return false;
    }
    visible = record->show;
    return true;
}

std::size_t UiService::documentCount() const noexcept { return impl_->documents.size(); }

UiDocumentHandle UiService::documentAt(std::size_t index) const noexcept {
    return index < impl_->documents.size() ? impl_->documents[index].handle : 0;
}

void UiService::setOnLocaleChanged(std::function<void()> callback) {
    impl_->config.onLocaleChanged = std::move(callback);
}

UiDocumentHandle UiService::loadDocument(std::string_view path, bool show, std::string* error) {
#if !defined(HBN_HAS_RMLUI)
    (void)path;
    (void)show;
    impl_->fail(error, "RmlUi is unavailable");
    return 0;
#else
    if (!impl_->initialized || impl_->context == nullptr) {
        impl_->fail(error, "UiService is not initialized");
        return 0;
    }
    if (path.empty()) {
        impl_->fail(error, "document path is empty");
        return 0;
    }
    Rml::ElementDocument* document =
        impl_->context->LoadDocument(Rml::String(path.data(), path.size()));
    if (document == nullptr) {
        impl_->fail(error, "RmlUi failed to load document: " + std::string(path));
        return 0;
    }
    if (show) {
        document->Show(Rml::ModalFlag::None, Rml::FocusFlag::Auto, Rml::ScrollFlag::None);
    }
    const UiDocumentHandle handle = impl_->nextDocument++;
    UiLoadedDocument record;
    record.handle = handle;
    record.document = document;
    record.show = show;
    record.path = std::string(path);
    impl_->documents.push_back(std::move(record));
    if (impl_->canAutoLocalize()) {
        applyLocalization(handle);
    }
    if (error != nullptr) {
        error->clear();
    }
    return handle;
#endif
}

UiDocumentHandle UiService::loadDocumentFromMemory(std::string_view rml, std::string_view source,
                                                   bool show, std::string* error) {
#if !defined(HBN_HAS_RMLUI)
    (void)rml;
    (void)source;
    (void)show;
    impl_->fail(error, "RmlUi is unavailable");
    return 0;
#else
    if (!impl_->initialized || impl_->context == nullptr) {
        impl_->fail(error, "UiService is not initialized");
        return 0;
    }
    Rml::ElementDocument* document = impl_->context->LoadDocumentFromMemory(
        Rml::String(rml.data(), rml.size()), Rml::String(source.data(), source.size()));
    if (document == nullptr) {
        impl_->fail(error, "RmlUi failed to load in-memory document");
        return 0;
    }
    if (show) {
        document->Show(Rml::ModalFlag::None, Rml::FocusFlag::Auto, Rml::ScrollFlag::None);
    }
    const UiDocumentHandle handle = impl_->nextDocument++;
    UiLoadedDocument record;
    record.handle = handle;
    record.document = document;
    record.fromMemory = true;
    record.show = show;
    record.rml = std::string(rml);
    record.source = std::string(source);
    impl_->documents.push_back(std::move(record));
    if (impl_->canAutoLocalize()) {
        applyLocalization(handle);
    }
    if (error != nullptr) {
        error->clear();
    }
    return handle;
#endif
}

void UiService::unloadDocument(UiDocumentHandle document) {
#if defined(HBN_HAS_RMLUI)
    if (impl_->context == nullptr) {
        return;
    }
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value != nullptr) {
        impl_->context->UnloadDocument(value);
    }
    std::erase_if(impl_->eventSubscriptions, [document](const Impl::EventSubscription& entry) {
        return entry.document == document;
    });
#endif
    impl_->documents.erase(std::remove_if(impl_->documents.begin(), impl_->documents.end(),
                                          [document](const UiLoadedDocument& entry) {
                                              return entry.handle == document;
                                          }),
                           impl_->documents.end());
}

void UiService::setVisible(UiDocumentHandle document, bool visible) {
#if defined(HBN_HAS_RMLUI)
    UiLoadedDocument* record = impl_->findRecord(document);
    if (record == nullptr) {
        return;
    }
    record->show = visible;
    auto* value = static_cast<Rml::ElementDocument*>(record->document);
    if (value == nullptr) {
        return;
    }
    if (visible) {
        value->Show(Rml::ModalFlag::None, Rml::FocusFlag::Auto, Rml::ScrollFlag::None);
    } else {
        value->Hide();
    }
#else
    (void)document;
    (void)visible;
#endif
}

bool UiService::reloadDocuments(std::string* error) {
#if !defined(HBN_HAS_RMLUI)
    impl_->fail(error, "RmlUi is unavailable");
    return false;
#else
    if (!impl_->initialized || impl_->context == nullptr) {
        impl_->fail(error, "UiService is not initialized");
        return false;
    }

    const std::vector<UiLoadedDocument> sources = impl_->documents;
    impl_->releaseFrameInput();
    for (const UiLoadedDocument& entry : impl_->documents) {
        auto* document = static_cast<Rml::ElementDocument*>(entry.document);
        if (document != nullptr) {
            impl_->context->UnloadDocument(document);
        }
    }
    impl_->documents.clear();
    impl_->context->Update();
    impl_->eventListeners.clear();
    impl_->eventSubscriptions.clear();
    if (impl_->renderer != nullptr) {
        Rml::ReleaseTextures(impl_->renderer.get());
        Rml::ReleaseCompiledGeometry(impl_->renderer.get());
    }
    Rml::Factory::ClearStyleSheetCache();
    Rml::Factory::ClearTemplateCache();

    std::vector<UiLoadedDocument> loaded;
    loaded.reserve(sources.size());
    std::string firstError;
    for (const UiLoadedDocument& source : sources) {
        Rml::ElementDocument* document = nullptr;
        if (source.fromMemory) {
            document = impl_->context->LoadDocumentFromMemory(Rml::String(source.rml),
                                                              Rml::String(source.source));
        } else {
            document = impl_->context->LoadDocument(Rml::String(source.path));
        }
        if (document == nullptr) {
            if (firstError.empty()) {
                const std::string& name = source.fromMemory ? source.source : source.path;
                firstError = "RmlUi failed to reload document: " + name;
            }
            continue;
        }
        if (source.show) {
            document->Show(Rml::ModalFlag::None, Rml::FocusFlag::Auto, Rml::ScrollFlag::None);
        } else {
            document->Hide();
        }
        UiLoadedDocument record = source;
        record.document = document;
        loaded.push_back(std::move(record));
    }
    impl_->documents = std::move(loaded);
    if (impl_->canAutoLocalize()) {
        for (const UiLoadedDocument& entry : impl_->documents) {
            if (!applyLocalization(entry.handle)) {
                if (firstError.empty()) {
                    firstError = "failed to apply localization while reloading UI";
                }
                break;
            }
        }
    }
    impl_->context->Update();

    if (!firstError.empty()) {
        impl_->fail(error, std::move(firstError));
        return false;
    }
    if (impl_->config.onLocaleChanged) {
        impl_->config.onLocaleChanged();
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

bool UiService::loadFonts(std::span<const std::string> fontPaths, std::string* error) {
#if !defined(HBN_HAS_RMLUI)
    (void)fontPaths;
    impl_->fail(error, "RmlUi is unavailable");
    return false;
#else
    if (!impl_->initialized || impl_->context == nullptr) {
        impl_->fail(error, "UiService is not initialized");
        return false;
    }
    bool loaded = true;
    std::string firstError;
    for (const std::string& path : fontPaths) {
        if (path.empty()) {
            continue;
        }
        if (std::find(impl_->loadedFonts.begin(), impl_->loadedFonts.end(), path) !=
            impl_->loadedFonts.end()) {
            continue;
        }
        if (!impl_->loadFontFile(path, {}, true)) {
            loaded = false;
            if (firstError.empty()) {
                firstError = "failed to load UI font: " + path;
            }
        }
    }
    if (!loaded) {
        impl_->fail(error, std::move(firstError));
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

std::vector<std::string> UiService::loadedFonts() const { return impl_->loadedFonts; }

bool UiService::onClick(UiDocumentHandle document, std::string_view elementId,
                        std::function<void()> callback) {
#if defined(HBN_HAS_RMLUI)
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr || elementId.empty() || !callback) {
        return false;
    }
    Rml::Element* element = value->GetElementById(Rml::String(elementId.data(), elementId.size()));
    if (element == nullptr) {
        return false;
    }
    auto listener = std::make_unique<UiClickListener>(std::move(callback));
    element->AddEventListener("click", listener.get(), false);
    impl_->eventListeners.push_back(std::move(listener));
    return true;
#else
    (void)document;
    (void)elementId;
    (void)callback;
    return false;
#endif
}

bool UiService::onClickDelegated(UiDocumentHandle document, std::string_view containerId,
                                 std::function<void(std::string)> callback) {
#if defined(HBN_HAS_RMLUI)
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr || containerId.empty() || !callback) {
        return false;
    }
    Rml::Element* container =
        value->GetElementById(Rml::String(containerId.data(), containerId.size()));
    if (container == nullptr) {
        return false;
    }
    auto listener = std::make_unique<UiClickDelegatedListener>(container, std::move(callback));
    container->AddEventListener("click", listener.get(), false);
    impl_->eventListeners.push_back(std::move(listener));
    return true;
#else
    (void)document;
    (void)containerId;
    (void)callback;
    return false;
#endif
}

bool UiService::onValueChanged(UiDocumentHandle document, std::string_view elementId,
                               std::function<void(std::string)> callback) {
#if defined(HBN_HAS_RMLUI)
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr || elementId.empty() || !callback) {
        return false;
    }
    Rml::Element* element = value->GetElementById(Rml::String(elementId.data(), elementId.size()));
    if (dynamic_cast<Rml::ElementFormControl*>(element) == nullptr) {
        return false;
    }
    auto listener = std::make_unique<UiValueChangedListener>(std::move(callback));
    element->AddEventListener("change", listener.get(), false);
    impl_->eventListeners.push_back(std::move(listener));
    return true;
#else
    (void)document;
    (void)elementId;
    (void)callback;
    return false;
#endif
}

bool UiService::subscribeEvent(UiDocumentHandle document, std::string_view elementId, int kind,
                               const int subscriptionId,
                               std::function<void(std::string, std::string)> callback) {
#if defined(HBN_HAS_RMLUI)
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr || elementId.empty() || !callback || kind < 0 || kind > 2) {
        return false;
    }
    Rml::Element* element = value->GetElementById(Rml::String(elementId.data(), elementId.size()));
    if (element == nullptr) {
        return false;
    }
    const std::string id(elementId);
    std::string eventName = "click";
    std::unique_ptr<Rml::EventListener> listener;
    switch (kind) {
    case 0:
        listener = std::make_unique<UiClickListener>(
            [callback = std::move(callback), id] { callback(id, std::string{}); });
        break;
    case 1:
        listener = std::make_unique<UiClickDelegatedListener>(
            element, [callback = std::move(callback)](std::string clicked) {
                callback(std::move(clicked), std::string{});
            });
        break;
    case 2:
        if (dynamic_cast<Rml::ElementFormControl*>(element) == nullptr) {
            return false;
        }
        eventName = "change";
        listener = std::make_unique<UiValueChangedListener>(
            [callback = std::move(callback), id](std::string changed) {
                callback(id, std::move(changed));
            });
        break;
    default:
        return false;
    }
    element->AddEventListener(eventName, listener.get(), false);
    impl_->eventSubscriptions.push_back(
        {subscriptionId, document, element, std::move(eventName), std::move(listener)});
    return true;
#else
    (void)document;
    (void)elementId;
    (void)kind;
    (void)subscriptionId;
    (void)callback;
    return false;
#endif
}

bool UiService::unsubscribeEvent(UiDocumentHandle document, const int subscriptionId) {
#if defined(HBN_HAS_RMLUI)
    const auto entry =
        std::find_if(impl_->eventSubscriptions.begin(), impl_->eventSubscriptions.end(),
                     [document, subscriptionId](const Impl::EventSubscription& value) {
                         return value.document == document && value.id == subscriptionId;
                     });
    if (entry == impl_->eventSubscriptions.end()) {
        return false;
    }
    if (entry->element != nullptr && entry->listener != nullptr) {
        entry->element->RemoveEventListener(entry->event, entry->listener.get());
    }
    impl_->eventSubscriptions.erase(entry);
    return true;
#else
    (void)document;
    (void)subscriptionId;
    return false;
#endif
}

bool UiService::elementExists(UiDocumentHandle document, std::string_view elementId) const {
#if defined(HBN_HAS_RMLUI)
    if (elementId.empty()) {
        return false;
    }
    Rml::ElementDocument* value = impl_->findDocument(document);
    return value != nullptr &&
           value->GetElementById(Rml::String(elementId.data(), elementId.size())) != nullptr;
#else
    (void)document;
    (void)elementId;
    return false;
#endif
}

std::string UiService::elementIdAtPoint(const float x, const float y) const {
#if defined(HBN_HAS_RMLUI)
    if (impl_->context == nullptr) {
        return {};
    }
    Rml::Element* element = impl_->context->GetElementAtPoint(Rml::Vector2f(x, y));
    while (element != nullptr) {
        const Rml::String& id = element->GetId();
        if (!id.empty()) {
            return std::string(id.c_str(), id.size());
        }
        element = element->GetParentNode();
    }
#else
    (void)x;
    (void)y;
#endif
    return {};
}
void UiService::setDimensions(std::uint16_t width, std::uint16_t height) {
    if (width == 0 || height == 0) {
        return;
    }
    impl_->width = width;
    impl_->height = height;
#if defined(HBN_HAS_RMLUI)
    if (impl_->context != nullptr) {
        impl_->context->SetDimensions(Rml::Vector2i(width, height));
    }
#endif
}

void UiService::setScale(float scale) {
    impl_->config.scale = std::max(scale, 0.01f);
#if defined(HBN_HAS_RMLUI)
    if (impl_->context != nullptr) {
        impl_->context->SetDensityIndependentPixelRatio(impl_->config.scale);
    }
#endif
}

void UiService::update(double deltaSeconds) {
    ZoneNamedN(hbnUiUpdateZone, "UiService::update", hbn::profile::tracyEnabled());
    HBN_PROFILE_SCOPE("UiService::update", hbn::profile::ProfileCategory::UI);
    impl_->elapsed += std::max(deltaSeconds, 0.0);
#if defined(HBN_HAS_RMLUI)
    if (impl_->system != nullptr) {
        impl_->system->now = impl_->elapsed;
    }
    if (impl_->context != nullptr) {
        impl_->context->Update();
    }
#endif
}

bool UiService::dispatchInput(const UiInputEvent& event) {
#if !defined(HBN_HAS_RMLUI)
    (void)event;
    return false;
#else
    if (impl_->context == nullptr) {
        return false;
    }
    switch (event.type) {
    case UiInputType::PointerMove:
        return !impl_->context->ProcessMouseMove(
            static_cast<int>(event.x), static_cast<int>(event.y), toRmlModifiers(event.modifiers));
    case UiInputType::PointerDown:
        return !impl_->context->ProcessMouseButtonDown(event.button,
                                                       toRmlModifiers(event.modifiers));
    case UiInputType::PointerUp:
        return !impl_->context->ProcessMouseButtonUp(event.button, toRmlModifiers(event.modifiers));
    case UiInputType::PointerWheel:
        return !impl_->context->ProcessMouseWheel(Rml::Vector2f{event.wheelX, event.wheelY},
                                                  toRmlModifiers(event.modifiers));
    case UiInputType::PointerLeave:
        return !impl_->context->ProcessMouseLeave();
    case UiInputType::KeyDown:
        return !impl_->context->ProcessKeyDown(toRmlKey(event.key),
                                               toRmlModifiers(event.modifiers));
    case UiInputType::KeyUp:
        return !impl_->context->ProcessKeyUp(toRmlKey(event.key), toRmlModifiers(event.modifiers));
    case UiInputType::Text:
        return !impl_->context->ProcessTextInput(Rml::Character(event.text));
    }
    return false;
#endif
}

void UiService::attachInput(hbn::InputService& input) {
#if defined(HBN_HAS_RMLUI)
    if (impl_->input == &input) {
        return;
    }
    impl_->detachInput();
#endif
    impl_->input = &input;
}

void UiService::detachInput() {
#if defined(HBN_HAS_RMLUI)
    impl_->detachInput();
#endif
}

bool UiService::pollInput() {
#if !defined(HBN_HAS_RMLUI)
    return false;
#else
    if (impl_->input == nullptr || impl_->context == nullptr) {
        return false;
    }
    return impl_->dispatchFrame(impl_->input->uiFrame());
#endif
}

bool UiService::dispatchInputFrame(const hbn::InputUiFrame& frame) {
#if !defined(HBN_HAS_RMLUI)
    (void)frame;
    return false;
#else
    return impl_->dispatchFrame(frame);
#endif
}

bool UiService::capturesPointer() const { return impl_->pointerCapture; }

bool UiService::capturesKeyboard() const { return impl_->keyboardCapture; }

bool UiService::capturesText() const { return impl_->textCapture; }

bool UiService::pointerOverUi() const {
#if !defined(HBN_HAS_RMLUI)
    return false;
#else
    return impl_->isPointerOverUi();
#endif
}

bool UiService::textInputFocused() const {
#if !defined(HBN_HAS_RMLUI)
    return false;
#else
    return impl_->isTextInputFocused();
#endif
}

bool UiService::loadLocalization(std::string_view json, std::string* error) {
#if !defined(HBN_HAS_RMLUI)
    (void)json;
    if (error != nullptr) {
        *error = "RmlUi is unavailable";
    }
    return false;
#else
    std::unordered_map<std::string, std::string> parsed;
    if (!parseLocalization(json, parsed, error)) {
        return false;
    }
    impl_->strings = std::move(parsed);
    impl_->missingStrings.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

std::string UiService::localize(std::string_view key) const {
#if defined(HBN_UI_HAS_L10N)
    if (impl_->localization != nullptr) {
        return impl_->localization->translate(key);
    }
#endif
    const auto found = impl_->strings.find(std::string(key));
    if (found != impl_->strings.end()) {
        return found->second;
    }
    if (impl_->missingStrings.insert(std::string(key)).second) {
        localizeMissing(key);
    }
    return std::string(key);
}

bool UiService::bindData(std::string_view name, std::string value, std::string* error) {
#if !defined(HBN_HAS_RMLUI)
    (void)name;
    (void)value;
    impl_->fail(error, "RmlUi is unavailable");
    return false;
#else
    if (impl_->context == nullptr || !impl_->dataModel) {
        impl_->fail(error, "UiService is not initialized");
        return false;
    }
    if (name.empty()) {
        impl_->fail(error, "data variable name is empty");
        return false;
    }

    const std::string key(name);
    if (const auto found = impl_->dataValues.find(key); found != impl_->dataValues.end()) {
        found->second = std::move(value);
        if (impl_->dataModelHandle) {
            impl_->dataModelHandle.DirtyVariable(Rml::String(key));
        }
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    if (!impl_->documents.empty()) {
        impl_->fail(error, "data variables must be bound before loading documents");
        return false;
    }
    impl_->dataValues.emplace(key, std::move(value));
    const bool bound = impl_->dataModel.BindFunc(
        Rml::String(key),
        [this, key](Rml::Variant& variant) {
            const auto found = impl_->dataValues.find(key);
            variant = found != impl_->dataValues.end() ? found->second : std::string{};
        },
        [this, key](const Rml::Variant& variant) {
            const auto found = impl_->dataValues.find(key);
            if (found != impl_->dataValues.end()) {
                found->second = variant.Get<Rml::String>();
            }
        });
    if (!bound) {
        impl_->dataValues.erase(key);
        impl_->fail(error, "failed to bind data variable: " + key);
        return false;
    }
    if (impl_->dataModelHandle) {
        impl_->dataModelHandle.DirtyVariable(Rml::String(key));
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
#endif
}

bool UiService::setData(std::string_view name, std::string value) {
#if !defined(HBN_HAS_RMLUI)
    (void)name;
    (void)value;
    return false;
#else
    const std::string key(name);
    const auto found = impl_->dataValues.find(key);
    if (found == impl_->dataValues.end()) {
        return false;
    }
    found->second = std::move(value);
    if (impl_->dataModelHandle) {
        impl_->dataModelHandle.DirtyVariable(Rml::String(key));
    }
    return true;
#endif
}

std::string UiService::data(std::string_view name) const {
#if !defined(HBN_HAS_RMLUI)
    (void)name;
    return {};
#else
    const auto found = impl_->dataValues.find(std::string(name));
    return found != impl_->dataValues.end() ? found->second : std::string{};
#endif
}

bool UiService::applyLocalization(UiDocumentHandle document) {
#if !defined(HBN_HAS_RMLUI)
    (void)document;
    return false;
#else
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr) {
        return false;
    }
    Rml::ElementList elements;
    value->QuerySelectorAll(elements, "[data-l10n]");
    for (Rml::Element* element : elements) {
        if (element == nullptr || !isTextOnlyElement(element)) {
            continue;
        }
        const Rml::String key = element->GetAttribute<Rml::String>("data-l10n", "");
        if (key.empty()) {
            continue;
        }
        const std::string text = localize(std::string_view(key.data(), key.size()));
        element->SetInnerRML(Rml::StringUtilities::EncodeRml(toRml(text)));
    }
    return true;
#endif
}

bool UiService::attachAssetService(hbn::asset::AssetService& service) {
#if !defined(HBN_UI_HAS_ASSET)
    (void)service;
    return false;
#else
    impl_->assetService = &service;
#if defined(HBN_HAS_RMLUI)
    if (impl_->files != nullptr) {
        impl_->files->setAssetService(impl_->assetService);
    }
#endif
    return true;
#endif
}

void UiService::detachAssetService() {
    impl_->assetService = nullptr;
#if defined(HBN_HAS_RMLUI)
    if (impl_->files != nullptr) {
        impl_->files->setAssetService(nullptr);
    }
#endif
}

bool UiService::attachLocalization(hbn::l10n::LocalizationService& service) {
#if !defined(HBN_UI_HAS_L10N)
    (void)service;
    return false;
#else
    impl_->localization = &service;
    return true;
#endif
}

void UiService::detachLocalization() { impl_->localization = nullptr; }

bool UiService::refreshLocalization() {
#if !defined(HBN_HAS_RMLUI)
    return false;
#else
    if (!impl_->initialized || impl_->context == nullptr) {
        return false;
    }
    if (!impl_->canAutoLocalize()) {
        return true;
    }
    for (const UiLoadedDocument& entry : impl_->documents) {
        if (!applyLocalization(entry.handle)) {
            return false;
        }
    }
    return true;
#endif
}

bool UiService::setLocalizedText(UiDocumentHandle document, std::string_view elementId,
                                 std::string_view key,
                                 std::span<const hbn::l10n::LocaleArgument> arguments) {
#if !defined(HBN_HAS_RMLUI)
    (void)document;
    (void)elementId;
    (void)key;
    (void)arguments;
    return false;
#else
    if (key.empty()) {
        return false;
    }
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr) {
        return false;
    }
    Rml::Element* element = value->GetElementById(Rml::String(elementId.data(), elementId.size()));
    if (element == nullptr) {
        return false;
    }

    std::string text;
#if defined(HBN_UI_HAS_L10N)
    if (impl_->localization != nullptr) {
        text = impl_->localization->translate(key, arguments);
    } else {
        if (!arguments.empty()) {
            return false;
        }
        text = localize(key);
    }
#else
    if (!arguments.empty()) {
        return false;
    }
    text = localize(key);
#endif
    element->SetInnerRML(Rml::StringUtilities::EncodeRml(toRml(text)));
    return true;
#endif
}

void UiService::setText(UiDocumentHandle document, std::string_view elementId,
                        std::string_view text) {
#if defined(HBN_HAS_RMLUI)
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr) {
        return;
    }
    Rml::Element* element = value->GetElementById(Rml::String(elementId.data(), elementId.size()));
    if (element == nullptr) {
        return;
    }
    element->SetInnerRML(Rml::StringUtilities::EncodeRml(Rml::String(text.data(), text.size())));
#else
    (void)document;
    (void)elementId;
    (void)text;
#endif
}

std::string UiService::text(UiDocumentHandle document, std::string_view elementId) const {
#if !defined(HBN_HAS_RMLUI)
    (void)document;
    (void)elementId;
    return {};
#else
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr) {
        return {};
    }
    Rml::Element* element = value->GetElementById(Rml::String(elementId.data(), elementId.size()));
    if (element == nullptr) {
        return {};
    }
    return element->GetInnerRML();
#endif
}

std::string UiService::value(UiDocumentHandle document, std::string_view elementId) const {
#if !defined(HBN_HAS_RMLUI)
    (void)document;
    (void)elementId;
    return {};
#else
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr) {
        return {};
    }
    Rml::Element* element = value->GetElementById(Rml::String(elementId.data(), elementId.size()));
    if (element == nullptr) {
        return {};
    }
    const auto* control = dynamic_cast<const Rml::ElementFormControl*>(element);
    return control != nullptr ? std::string(control->GetValue().c_str()) : std::string{};
#endif
}

bool UiService::setValue(UiDocumentHandle document, std::string_view elementId,
                         std::string_view text) {
#if !defined(HBN_HAS_RMLUI)
    (void)document;
    (void)elementId;
    (void)text;
    return false;
#else
    Rml::ElementDocument* value = impl_->findDocument(document);
    if (value == nullptr) {
        return false;
    }
    Rml::Element* element = value->GetElementById(Rml::String(elementId.data(), elementId.size()));
    auto* control = element != nullptr ? dynamic_cast<Rml::ElementFormControl*>(element) : nullptr;
    if (control == nullptr) {
        return false;
    }
    control->SetValue(Rml::String(text.data(), text.size()));
    return true;
#endif
}

bool UiService::setStyle(UiDocumentHandle document, std::string_view elementId,
                         std::string_view property, std::string_view value) {
#if !defined(HBN_HAS_RMLUI)
    (void)document;
    (void)elementId;
    (void)property;
    (void)value;
    return false;
#else
    Rml::ElementDocument* current = impl_->findDocument(document);
    if (current == nullptr) {
        return false;
    }
    Rml::Element* element =
        current->GetElementById(Rml::String(elementId.data(), elementId.size()));
    if (element == nullptr) {
        return false;
    }
    return element->SetProperty(Rml::String(property.data(), property.size()),
                                Rml::String(value.data(), value.size()));
#endif
}

std::uint16_t UiService::width() const noexcept { return impl_->width; }

std::uint16_t UiService::height() const noexcept { return impl_->height; }

} // namespace hbn::ui
