#include "profiler_window.hpp"

#include <hbn/editor/editor_localization.hpp>
#include <hbn/render/render_device.hpp>

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace hbn::editor {
namespace {

const char* categoryName(const profile::ProfileCategory category) noexcept {
    switch (category) {
    case profile::ProfileCategory::Frame:
        return "Frame";
    case profile::ProfileCategory::World:
        return "World";
    case profile::ProfileCategory::Render:
        return "Render";
    case profile::ProfileCategory::Asset:
        return "Asset";
    case profile::ProfileCategory::Script:
        return "Script";
    case profile::ProfileCategory::Physics:
        return "Physics";
    case profile::ProfileCategory::Audio:
        return "Audio";
    case profile::ProfileCategory::UI:
        return "UI";
    case profile::ProfileCategory::Editor:
        return "Editor";
    case profile::ProfileCategory::Debug:
        return "Debug";
    }
    return "Unknown";
}

ImU32 categoryColor(const profile::ProfileCategory category) noexcept {
    switch (category) {
    case profile::ProfileCategory::Frame:
        return IM_COL32(150, 150, 160, 220);
    case profile::ProfileCategory::World:
        return IM_COL32(76, 150, 235, 220);
    case profile::ProfileCategory::Render:
        return IM_COL32(240, 150, 60, 220);
    case profile::ProfileCategory::Asset:
        return IM_COL32(80, 190, 120, 220);
    case profile::ProfileCategory::Script:
        return IM_COL32(180, 120, 240, 220);
    case profile::ProfileCategory::Physics:
        return IM_COL32(70, 200, 205, 220);
    case profile::ProfileCategory::Audio:
        return IM_COL32(235, 110, 180, 220);
    case profile::ProfileCategory::UI:
        return IM_COL32(225, 205, 80, 220);
    case profile::ProfileCategory::Editor:
        return IM_COL32(110, 190, 220, 220);
    case profile::ProfileCategory::Debug:
        return IM_COL32(235, 90, 90, 220);
    }
    return IM_COL32(180, 180, 180, 220);
}

float maximumValue(const std::vector<float>& values, const float fallback) {
    float maximum = 0.0F;
    for (const float value : values) {
        maximum = std::max(maximum, value);
    }
    return maximum > 0.0F ? maximum * 1.1F : fallback;
}

void drawSeries(const char* id, const std::vector<float>& values, const float maximum,
                const char* label) {
    if (values.empty()) {
        return;
    }
    ImGui::TextUnformatted(label);
    ImGui::PlotLines(id, values.data(), static_cast<int>(values.size()), 0, nullptr, 0.0F, maximum,
                     ImVec2(-1.0F, 54.0F));
}

} // namespace

void ProfilerWindow::draw(EditorProfilerModel& model, bool* open,
                          hbn::render::RenderDevice* renderDevice, std::string* captureStatus) {
    if (open == nullptr || !*open) {
        return;
    }

    std::string localCaptureStatus;
    std::string& captureStatusText = captureStatus != nullptr ? *captureStatus : localCaptureStatus;

    model.refresh();
    ImGui::SetNextWindowSize(ImVec2(760.0F, 560.0F), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(trId("Profiler", "Profiler").c_str(), open, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }

    bool enabled = model.enabled();
    if (ImGui::Checkbox(tr("Enabled"), &enabled)) {
        model.setEnabled(enabled);
    }
    ImGui::SameLine();
    bool paused = model.paused();
    if (ImGui::Checkbox(tr("Pause"), &paused)) {
        model.setPaused(paused);
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Clear"))) {
        model.clear();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0F);
    ImGui::InputFloat(tr("Frame budget (ms)"), &frameBudgetMs_, 0.1F, 1.0F, "%.1f");
    ImGui::SameLine();
    const bool captureAvailable = renderDevice != nullptr && renderDevice->initialized() &&
                                  renderDevice->gpuCaptureAvailable();
    ImGui::BeginDisabled(!captureAvailable);
    if (ImGui::Button(tr("Capture GPU frame"))) {
        std::string captureError;
        if (renderDevice != nullptr && renderDevice->requestGpuCapture(&captureError)) {
            captureStatusText = tr("GPU capture requested for the next frame.");
        } else {
            captureStatusText = tr("GPU capture failed: ");
            captureStatusText += captureError.empty()
                                     ? std::string(tr("RenderDoc is not available."))
                                     : captureError;
        }
    }
    ImGui::EndDisabled();
    if (!captureAvailable && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", tr("RenderDoc is not available."));
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Open Tracy"))) {
        captureStatusText = tr("Start Tracy and connect to the editor process.");
    }
    if (!captureStatusText.empty()) {
        ImGui::TextWrapped("%s", captureStatusText.c_str());
    }

    if (ImGui::Button(tr("Fit"))) {
        model.fitAll();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("Latest"))) {
        model.fitLatest();
    }
    ImGui::SameLine();
    if (model.topLevelOnly()) {
        ImGui::TextUnformatted(tr("Top-level only"));
    }
    ImGui::SameLine();
    ImGui::Text(tr("Timeline: %.2f - %.2f ms  frames=%zu"), model.viewStartMs(), model.viewEndMs(),
                model.visibleFrameCount());

    if (model.frames().empty()) {
        ImGui::TextUnformatted(tr("No frames captured."));
        ImGui::End();
        return;
    }

    ImGui::BeginChild("##profiler_timeline", ImVec2(0.0F, 220.0F), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const ImVec2 canvasPosition = ImGui::GetCursorScreenPos();
    ImVec2 canvasSize = ImGui::GetContentRegionAvail();
    canvasSize.x = std::max(1.0F, canvasSize.x);
    canvasSize.y = std::max(1.0F, canvasSize.y);
    ImGui::Dummy(canvasSize);
    const bool canvasHovered = ImGui::IsItemHovered();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 canvasEnd{canvasPosition.x + canvasSize.x, canvasPosition.y + canvasSize.y};
    const double spanMs = std::max(1.0e-3, model.viewEndMs() - model.viewStartMs());
    const auto xAt = [&](const double absoluteMs) {
        return canvasPosition.x +
               static_cast<float>((absoluteMs - model.viewStartMs()) / spanMs) * canvasSize.x;
    };

    drawList->PushClipRect(canvasPosition, canvasEnd, true);
    drawList->AddRectFilled(canvasPosition, canvasEnd, IM_COL32(24, 24, 28, 255));

    const std::vector<EditorProfilerFrameView> visibleFrames = model.visibleFrames();
    const float frameY = canvasPosition.y + 5.0F;
    for (const EditorProfilerFrameView& frame : visibleFrames) {
        const float left = xAt(frame.startMs);
        const float right = xAt(frame.endMs);
        const float frameWidth = std::max(1.0F, right - left);
        if (frame.selected) {
            drawList->AddRectFilled(ImVec2(left, canvasPosition.y + 1.0F),
                                    ImVec2(left + frameWidth, canvasEnd.y - 1.0F),
                                    IM_COL32(70, 70, 40, 60));
        }
        drawList->AddLine(ImVec2(left, canvasPosition.y), ImVec2(left, canvasEnd.y),
                          IM_COL32(90, 90, 100, 180));
        const double durationMs = std::max(0.0, frame.endMs - frame.startMs);
        const float cpuWidth = static_cast<float>(durationMs / spanMs) * canvasSize.x;
        const double gpuMs = frame.frame->gpuMs;
        const float gpuWidth = static_cast<float>(gpuMs / spanMs) * canvasSize.x;
        drawList->AddRectFilled(ImVec2(left, frameY), ImVec2(left + cpuWidth, frameY + 3.0F),
                                IM_COL32(80, 170, 255, 255));
        drawList->AddRectFilled(ImVec2(left, frameY + 3.0F), ImVec2(left + gpuWidth, frameY + 6.0F),
                                IM_COL32(245, 185, 70, 255));
        if (frame.selected) {
            drawList->AddRect(ImVec2(left, canvasPosition.y + 1.0F),
                              ImVec2(left + frameWidth, canvasEnd.y - 1.0F),
                              IM_COL32(255, 220, 90, 220));
        }
    }

    const std::vector<EditorProfilerScopeView> scopes = model.timelineScopes();
    const float scopeTop = canvasPosition.y + 24.0F;
    constexpr float rowHeight = 15.0F;
    const ImVec2 mousePosition = ImGui::GetIO().MousePos;
    const EditorProfilerScopeView* hoveredScope = nullptr;
    for (const EditorProfilerScopeView& scope : scopes) {
        const float top = scopeTop + static_cast<float>(scope.scope->depth) * rowHeight;
        if (top + rowHeight > canvasEnd.y) {
            continue;
        }
        const float left = xAt(scope.startMs);
        const float right = xAt(scope.endMs);
        const float width = std::max(1.0F, right - left);
        const ImVec2 minimum{left, top};
        const ImVec2 maximum{left + width, top + rowHeight - 2.0F};
        drawList->AddRectFilled(minimum, maximum, categoryColor(scope.scope->category));
        drawList->AddRect(minimum, maximum, IM_COL32(20, 20, 24, 180));
        if (width > 36.0F) {
            drawList->AddText(ImVec2(left + 3.0F, top + 1.0F), IM_COL32(15, 15, 18, 255),
                              scope.scope->name);
        }
        if (mousePosition.x >= minimum.x && mousePosition.x <= maximum.x &&
            mousePosition.y >= minimum.y && mousePosition.y <= maximum.y) {
            hoveredScope = &scope;
        }
    }

    if (canvasHovered && hoveredScope != nullptr) {
        ImGui::BeginTooltip();
        ImGui::Text(tr("Frame %llu  scopes=%u  dropped=%u"),
                    static_cast<unsigned long long>(hoveredScope->frame->frameIndex),
                    static_cast<unsigned>(hoveredScope->frame->scopeCount),
                    static_cast<unsigned>(hoveredScope->frame->droppedScopes));
        ImGui::TextUnformatted(hoveredScope->scope->name);
        ImGui::Text(tr("Category: %s"), tr(categoryName(hoveredScope->scope->category)));
        ImGui::Text(tr("Start %.2f ms  End %.2f ms"), hoveredScope->startMs, hoveredScope->endMs);
        ImGui::Text(tr("Total %.2f ms  Self %.2f ms"), hoveredScope->totalMs, hoveredScope->selfMs);
        ImGui::EndTooltip();
    }

    if (canvasHovered) {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.MouseWheel != 0.0F) {
            const double anchorMs =
                model.viewStartMs() +
                static_cast<double>((io.MousePos.x - canvasPosition.x) / canvasSize.x) * spanMs;
            model.zoom(std::pow(0.85, static_cast<double>(io.MouseWheel)), anchorMs);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle)) {
            model.pan(-static_cast<double>(io.MouseDelta.x) / canvasSize.x * spanMs);
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            const double clickMs =
                model.viewStartMs() +
                static_cast<double>((io.MousePos.x - canvasPosition.x) / canvasSize.x) * spanMs;
            model.selectFrameAt(clickMs);
        }
    }
    drawList->PopClipRect();
    ImGui::EndChild();

    if (ImGui::CollapsingHeader(tr("Filters"), ImGuiTreeNodeFlags_DefaultOpen)) {
        EditorProfilerFilter filter = model.filter();
        bool filterChanged = false;
        char nameBuffer[96]{};
        std::snprintf(nameBuffer, sizeof(nameBuffer), "%s", filter.name.c_str());
        if (ImGui::InputText(tr("Name"), nameBuffer, sizeof(nameBuffer))) {
            filter.name = nameBuffer;
            filterChanged = true;
        }
        std::array<const char*, 11> categories{
            tr("All"),     tr("Frame"), tr("World"), tr("Render"), tr("Asset"), tr("Script"),
            tr("Physics"), tr("Audio"), tr("UI"),    tr("Editor"), tr("Debug")};
        int categoryIndex = 0;
        if (filter.category.has_value()) {
            categoryIndex = static_cast<int>(*filter.category) + 1;
        }
        if (ImGui::Combo(tr("Category"), &categoryIndex, categories.data(),
                         static_cast<int>(categories.size()))) {
            filter.category = categoryIndex <= 0
                                  ? std::optional<profile::ProfileCategory>{}
                                  : std::optional<profile::ProfileCategory>{
                                        static_cast<profile::ProfileCategory>(categoryIndex - 1)};
            filterChanged = true;
        }
        float minimumMs = filter.minDurationMs;
        if (ImGui::InputFloat(tr("Min duration (ms)"), &minimumMs, 0.1F, 1.0F, "%.2f")) {
            filter.minDurationMs = std::max(0.0F, minimumMs);
            filterChanged = true;
        }
        if (filterChanged) {
            model.setFilter(std::move(filter));
        }
    }

    const profile::ProfileFrame* selected = model.selectedFrame();
    if (selected == nullptr) {
        ImGui::TextUnformatted(tr("Click a frame in the timeline to inspect it."));
    } else {
        ImGui::Text(tr("Frame %llu  scopes=%u  dropped=%u"),
                    static_cast<unsigned long long>(selected->frameIndex),
                    static_cast<unsigned>(selected->scopeCount),
                    static_cast<unsigned>(selected->droppedScopes));
        ImGui::Text(tr("CPU %.2f ms  GPU (est.) %.2f ms  Draw calls %u"), selected->cpuTotalMs,
                    selected->gpuMs, selected->external.drawCalls);
        ImGui::Text(tr("Working set %.1f MB  Texture %.1f MB  Render target %.1f MB"),
                    static_cast<double>(selected->external.processWorkingSetBytes) /
                        (1024.0 * 1024.0),
                    static_cast<double>(selected->external.textureBytes) / (1024.0 * 1024.0),
                    static_cast<double>(selected->external.renderTargetBytes) / (1024.0 * 1024.0));
        ImGui::Text(tr("Entities %llu  Asset handles %llu"),
                    static_cast<unsigned long long>(selected->external.entityCount),
                    static_cast<unsigned long long>(selected->external.assetHandles));
        ImGui::Checkbox(tr("Sort by self"), &sortBySelf_);
        const std::vector<EditorProfilerScopeView> topScopes = model.topScopes(64, sortBySelf_);
        if (ImGui::BeginTable("##profiler_top_scopes", 5,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_ScrollY,
                              ImVec2(0.0F, 190.0F))) {
            ImGui::TableSetupColumn(tr("Scope"));
            ImGui::TableSetupColumn(tr("Category"));
            ImGui::TableSetupColumn(tr("Total"));
            ImGui::TableSetupColumn(tr("Self"));
            ImGui::TableSetupColumn(tr("Start"));
            ImGui::TableHeadersRow();
            for (const EditorProfilerScopeView& scope : topScopes) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(scope.scope->name);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(tr(categoryName(scope.scope->category)));
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", scope.totalMs);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", scope.selfMs);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f", scope.startMs);
            }
            ImGui::EndTable();
        }
    }

    if (ImGui::CollapsingHeader(tr("Graphs"))) {
        const std::vector<EditorProfilerFrameView> allFrames = model.frames();
        std::vector<float> cpu;
        std::vector<float> gpu;
        std::vector<float> workingSet;
        std::vector<float> textureMemory;
        std::vector<float> renderTargetMemory;
        std::vector<float> drawCalls;
        cpu.reserve(allFrames.size());
        gpu.reserve(allFrames.size());
        workingSet.reserve(allFrames.size());
        textureMemory.reserve(allFrames.size());
        renderTargetMemory.reserve(allFrames.size());
        drawCalls.reserve(allFrames.size());
        for (const EditorProfilerFrameView& frame : allFrames) {
            cpu.push_back(frame.frame->cpuTotalMs);
            gpu.push_back(static_cast<float>(frame.frame->gpuMs));
            workingSet.push_back(static_cast<float>(frame.frame->external.processWorkingSetBytes) /
                                 (1024.0F * 1024.0F));
            textureMemory.push_back(static_cast<float>(frame.frame->external.textureBytes) /
                                    (1024.0F * 1024.0F));
            renderTargetMemory.push_back(
                static_cast<float>(frame.frame->external.renderTargetBytes) / (1024.0F * 1024.0F));
            drawCalls.push_back(static_cast<float>(frame.frame->external.drawCalls));
        }
        ImGui::TextUnformatted(tr("CPU frame"));
        ImGui::PlotLines("##profiler_cpu", cpu.data(), static_cast<int>(cpu.size()), 0, nullptr,
                         0.0F, 33.3F, ImVec2(-1.0F, 54.0F));
        const ImVec2 cpuMinimum = ImGui::GetItemRectMin();
        const ImVec2 cpuMaximum = ImGui::GetItemRectMax();
        const float budgetRatio = std::clamp(frameBudgetMs_ / 33.3F, 0.0F, 1.0F);
        ImGui::GetWindowDrawList()->AddLine(
            ImVec2(cpuMinimum.x, cpuMaximum.y - budgetRatio * (cpuMaximum.y - cpuMinimum.y)),
            ImVec2(cpuMaximum.x, cpuMaximum.y - budgetRatio * (cpuMaximum.y - cpuMinimum.y)),
            IM_COL32(240, 75, 75, 220), 1.5F);
        drawSeries("##profiler_gpu", gpu, 33.3F, tr("GPU frame"));
        drawSeries("##profiler_working_set", workingSet, maximumValue(workingSet, 1.0F),
                   tr("Working set"));
        drawSeries("##profiler_texture_memory", textureMemory, maximumValue(textureMemory, 1.0F),
                   tr("Texture memory"));
        drawSeries("##profiler_render_target", renderTargetMemory,
                   maximumValue(renderTargetMemory, 1.0F), tr("Render target memory"));
        drawSeries("##profiler_draw_calls", drawCalls, maximumValue(drawCalls, 1.0F),
                   tr("Draw calls"));
        if (!cpu.empty()) {
            const float peakCpu = *std::max_element(cpu.begin(), cpu.end());
            ImGui::Text(tr("CPU current %.2f ms  peak %.2f ms"), cpu.back(), peakCpu);
        }
        if (!gpu.empty()) {
            const float peakGpu = *std::max_element(gpu.begin(), gpu.end());
            ImGui::Text(tr("GPU current %.2f ms  peak %.2f ms"), gpu.back(), peakGpu);
        }
    }

    ImGui::End();
}

} // namespace hbn::editor
