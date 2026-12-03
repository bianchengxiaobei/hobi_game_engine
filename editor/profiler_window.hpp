#pragma once

#include <hbn/editor/editor_profiler.hpp>

#include <string>

namespace hbn::editor {

class ProfilerWindow {
  public:
    void draw(EditorProfilerModel& model, bool* open);

  private:
    float frameBudgetMs_ = 16.6F;
    bool sortBySelf_ = false;
    std::string captureStatus_;
};

} // namespace hbn::editor
