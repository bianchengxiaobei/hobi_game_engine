#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace hbn::ui {

class UiService;

class VideoSubtitleOverlay {
  public:
    // The UiService must outlive this overlay.
    bool initialize(UiService& ui, std::string* error = nullptr);
    void shutdown() noexcept;

    bool initialized() const noexcept;
    bool visible() const noexcept;
    std::string text() const;

    void setText(std::string_view text);
    void setVisible(bool visible);

  private:
    UiService* ui_ = nullptr;
    std::uint32_t document_ = 0;
    bool visible_ = false;
};

} // namespace hbn::ui
