#pragma once

#include <hbn/editor/editor_asset_import.hpp>

#include <array>
#include <map>
#include <string>

namespace hbn::editor {

class EditorAssetImportWindow {
  public:
    void draw(EditorAssetImport& model);

  private:
    std::array<char, 256> filter_{};
    std::map<std::string, std::array<char, 256>> settingBuffers_;
    std::string actionStatus_;
    bool filterInitialized_ = false;
};

} // namespace hbn::editor
