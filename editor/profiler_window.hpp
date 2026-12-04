#pragma once

#include <hbn/editor/editor_profiler.hpp>

#include <string>

namespace hbn::render {
class RenderDevice;
}

namespace hbn::editor {

class ProfilerWindow {
  public:
    void draw(EditorProfilerModel& model, bool* open,
              hbn::render::RenderDevice* renderDevice = nullptr,
              std::string* captureStatus = nullptr);

  private:
    float frameBudgetMs_ = 16.6F;
    bool sortBySelf_ = false;
};

} // namespace hbn::editor
