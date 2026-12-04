#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::diagnostics {
class ConsoleService;
}

namespace hbn::editor {

struct EditorConsoleBatchLineResult {
    std::size_t line = 0;
    std::string command;
    std::string argsJson;
    bool ok = false;
    bool skipped = false;
    std::string text;
    std::string error;
};

struct EditorConsoleBatchOptions {
    bool dryRun = false;
    bool continueOnError = false;
};

struct EditorConsoleBatchResult {
    bool ok = true;
    bool mutated = false;
    std::size_t applied = 0;
    std::size_t skipped = 0;
    std::size_t failedLine = 0;
    std::string error;
    std::vector<EditorConsoleBatchLineResult> lines;
};

// Executes editor Console commands from JSONL lines shaped as
// {"cmd":"entity.create","args":{...}}. Write commands run through the same
// ConsoleService bridge as single commands, so each successful write pushes an
// EditorCommandStack snapshot. In dry-run mode write commands are skipped;
// read-only commands still execute so the input can be inspected safely.
EditorConsoleBatchResult runEditorConsoleBatch(std::string_view jsonl,
                                               hbn::diagnostics::ConsoleService& console,
                                               const EditorConsoleBatchOptions& options = {});

} // namespace hbn::editor
