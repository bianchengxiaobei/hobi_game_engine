#include "game_console.hpp"

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
#include <imgui.h>
#endif

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

namespace hbn::game {

namespace {

#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)

ImGuiKey imGuiKeyFromVirtualKey(const int key) {
    if (key >= 0x41 && key <= 0x5A) {
        return static_cast<ImGuiKey>(ImGuiKey_A + key - 0x41);
    }
    if (key >= 0x30 && key <= 0x39) {
        return static_cast<ImGuiKey>(ImGuiKey_0 + key - 0x30);
    }
    if (key >= 0x60 && key <= 0x69) {
        return static_cast<ImGuiKey>(ImGuiKey_Keypad0 + key - 0x60);
    }
    if (key >= 0x70 && key <= 0x7B) {
        return static_cast<ImGuiKey>(ImGuiKey_F1 + key - 0x70);
    }
    switch (key) {
    case 0x08:
        return ImGuiKey_Backspace;
    case 0x09:
        return ImGuiKey_Tab;
    case 0x0D:
        return ImGuiKey_Enter;
    case 0x10:
        return ImGuiKey_LeftShift;
    case 0x11:
        return ImGuiKey_LeftCtrl;
    case 0x12:
        return ImGuiKey_LeftAlt;
    case 0x1B:
        return ImGuiKey_Escape;
    case 0x20:
        return ImGuiKey_Space;
    case 0x21:
        return ImGuiKey_PageUp;
    case 0x22:
        return ImGuiKey_PageDown;
    case 0x23:
        return ImGuiKey_End;
    case 0x24:
        return ImGuiKey_Home;
    case 0x25:
        return ImGuiKey_LeftArrow;
    case 0x26:
        return ImGuiKey_UpArrow;
    case 0x27:
        return ImGuiKey_RightArrow;
    case 0x28:
        return ImGuiKey_DownArrow;
    case 0x2D:
        return ImGuiKey_Insert;
    case 0x2E:
        return ImGuiKey_Delete;
    case 0x5B:
        return ImGuiKey_LeftSuper;
    case 0x6A:
        return ImGuiKey_KeypadMultiply;
    case 0x6B:
        return ImGuiKey_KeypadAdd;
    case 0x6D:
        return ImGuiKey_KeypadSubtract;
    case 0x6E:
        return ImGuiKey_KeypadDecimal;
    case 0x6F:
        return ImGuiKey_KeypadDivide;
    case 0xBA:
        return ImGuiKey_Semicolon;
    case 0xBB:
        return ImGuiKey_Equal;
    case 0xBC:
        return ImGuiKey_Comma;
    case 0xBD:
        return ImGuiKey_Minus;
    case 0xBE:
        return ImGuiKey_Period;
    case 0xBF:
        return ImGuiKey_Slash;
    case 0xC0:
        return ImGuiKey_GraveAccent;
    case 0xDB:
        return ImGuiKey_LeftBracket;
    case 0xDC:
        return ImGuiKey_Backslash;
    case 0xDD:
        return ImGuiKey_RightBracket;
    case 0xDE:
        return ImGuiKey_Apostrophe;
    default:
        return ImGuiKey_None;
    }
}

int consoleInputTextCallback(ImGuiInputTextCallbackData* data) {
    if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
        auto* text = static_cast<std::string*>(data->UserData);
        text->resize(static_cast<std::size_t>(data->BufTextLen));
        data->Buf = text->data();
    }
    return 0;
}

ImVec4 entryColor(const diagnostics::ConsoleEntry& entry) {
    switch (entry.kind) {
    case diagnostics::ConsoleEntryKind::Input:
        return ImVec4(0.55F, 0.78F, 0.55F, 1.0F);
    case diagnostics::ConsoleEntryKind::Error:
        return ImVec4(1.0F, 0.43F, 0.35F, 1.0F);
    case diagnostics::ConsoleEntryKind::Log:
        if (entry.level >= LogLevel::Error) {
            return ImVec4(1.0F, 0.43F, 0.35F, 1.0F);
        }
        if (entry.level == LogLevel::Warn) {
            return ImVec4(0.95F, 0.78F, 0.35F, 1.0F);
        }
        return ImVec4(0.62F, 0.68F, 0.75F, 1.0F);
    case diagnostics::ConsoleEntryKind::Output:
    default:
        return ImVec4(0.85F, 0.88F, 0.92F, 1.0F);
    }
}

#endif

} // namespace

GameConsole::GameConsole(diagnostics::ConsoleService& console) : console_(console) {}

GameConsole::~GameConsole() {
    for (const std::string& name : registeredCommands_) {
        console_.unregisterCommand(name);
    }
}

void GameConsole::registerRuntimeCommands() {
    if (commandsRegistered_) {
        return;
    }
    commandsRegistered_ = true;

    auto registerOne = [this](diagnostics::ConsoleCommandDesc desc,
                              diagnostics::ConsoleHandler handler) {
        const std::string name = desc.name;
        if (console_.registerCommand(std::move(desc), std::move(handler))) {
            registeredCommands_.push_back(name);
        }
    };

    registerOne(diagnostics::ConsoleCommandDesc{"help", "help [command]",
                                                "List runtime console commands", "console", false},
                [this](const std::span<const std::string_view> args) {
                    std::string text;
                    if (args.empty()) {
                        for (const diagnostics::ConsoleCommandDesc& command : console_.commands()) {
                            if (!text.empty()) {
                                text.push_back('\n');
                            }
                            text.append(command.name);
                            if (!command.help.empty()) {
                                text.append(" - ");
                                text.append(command.help);
                            }
                        }
                        return diagnostics::ConsoleResult{true, std::move(text), {}};
                    }
                    if (args.size() > 1) {
                        return diagnostics::ConsoleResult{false, {}, "usage: help [command]"};
                    }
                    for (const diagnostics::ConsoleCommandDesc& command :
                         console_.commands(args[0])) {
                        if (command.name != args[0]) {
                            continue;
                        }
                        std::string detail = command.name;
                        if (!command.usage.empty()) {
                            detail.append(" ");
                            detail.append(command.usage);
                        }
                        if (!command.help.empty()) {
                            detail.append("\n");
                            detail.append(command.help);
                        }
                        return diagnostics::ConsoleResult{true, std::move(detail), {}};
                    }
                    return diagnostics::ConsoleResult{
                        false, {}, "unknown command: " + std::string(args[0])};
                });

    registerOne(diagnostics::ConsoleCommandDesc{"echo", "echo <text...>", "Print the supplied text",
                                                "console", false},
                [](const std::span<const std::string_view> args) {
                    std::string text;
                    for (const std::string_view arg : args) {
                        if (!text.empty()) {
                            text.push_back(' ');
                        }
                        text.append(arg);
                    }
                    return diagnostics::ConsoleResult{true, std::move(text), {}};
                });
}

diagnostics::ConsoleResult GameConsole::execute(const std::string_view line) {
    return console_.execute(line);
}

bool GameConsole::open() const noexcept { return open_; }

void GameConsole::setOpen(const bool open) {
    if (open_ == open) {
        return;
    }
    open_ = open;
    if (open_) {
        pendingFocus_ = true;
        skipNextText_ = true;
        scrollToBottom_ = true;
    } else {
        pendingFocus_ = false;
        skipNextText_ = false;
    }
}

void GameConsole::toggle() { setOpen(!open_); }

void GameConsole::clearEntries() {
    console_.clearEntries();
    entries_.clear();
    lastSequence_ = 0;
    scrollToBottom_ = true;
}

void GameConsole::refreshEntries() {
    std::vector<diagnostics::ConsoleEntry> fresh = console_.entriesSince(lastSequence_);
    if (fresh.empty()) {
        return;
    }
    for (diagnostics::ConsoleEntry& entry : fresh) {
        lastSequence_ = std::max(lastSequence_, entry.sequence);
        entries_.push_back(std::move(entry));
    }
    constexpr std::size_t kMaxEntries = 2000;
    if (entries_.size() > kMaxEntries) {
        entries_.erase(entries_.begin(), entries_.begin() + static_cast<std::ptrdiff_t>(
                                                                entries_.size() - kMaxEntries));
    }
    scrollToBottom_ = true;
}

void GameConsole::submit() {
    const std::string line = input_;
    input_.clear();
    if (line.empty()) {
        return;
    }
    const diagnostics::ConsoleResult result = execute(line);
    statusError_ = !result.ok;
    status_ = result.ok ? result.text : result.error;
    if (status_.empty()) {
        status_ = result.ok ? "ok" : "command failed";
    }
}

void GameConsole::draw() {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    if (!open_) {
        return;
    }
    refreshEntries();

    ImGui::SetNextWindowSize(ImVec2(640.0F, 360.0F), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Console", &open_, ImGuiWindowFlags_NoCollapse)) {
        ImGui::End();
        return;
    }
    if (!open_) {
        ImGui::End();
        return;
    }

    if (ImGui::BeginChild("##console-entries", ImVec2(0.0F, -58.0F), ImGuiChildFlags_Borders,
                          ImGuiWindowFlags_HorizontalScrollbar)) {
        if (entries_.empty()) {
            ImGui::TextDisabled("No console entries.");
        }
        for (const diagnostics::ConsoleEntry& entry : entries_) {
            std::string line = entry.text;
            if (entry.kind == diagnostics::ConsoleEntryKind::Input) {
                line.insert(0, "> ");
            }
            ImGui::PushStyleColor(ImGuiCol_Text, entryColor(entry));
            ImGui::TextUnformatted(line.c_str());
            ImGui::PopStyleColor();
        }
        if (scrollToBottom_) {
            ImGui::SetScrollHereY(1.0F);
            scrollToBottom_ = false;
        }
    }
    ImGui::EndChild();

    const bool focusInput = pendingFocus_;
    pendingFocus_ = false;
    if (focusInput) {
        ImGui::SetKeyboardFocusHere();
    }
    ImGui::SetNextItemWidth(-90.0F);
    const bool entered = ImGui::InputTextWithHint(
        "##console-input", "command", input_.data(), input_.capacity() + 1,
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CallbackResize,
        consoleInputTextCallback, &input_);
    ImGui::SameLine();
    const bool run = ImGui::Button("Run");
    ImGui::SameLine();
    if (ImGui::Button("Clear")) {
        clearEntries();
    }
    if (entered || run) {
        submit();
    }

    if (!status_.empty()) {
        const ImVec4 color =
            statusError_ ? ImVec4(1.0F, 0.43F, 0.35F, 1.0F) : ImVec4(0.62F, 0.78F, 0.65F, 1.0F);
        ImGui::TextColored(color, "%s", status_.c_str());
    }

    ImGui::End();
#else
    open_ = false;
#endif
}

void GameConsole::feedInput(const InputUiFrame& frame) {
#if defined(HBN_HAS_HBG) || defined(HBN_HAS_HDRP)
    if (!open_ || ImGui::GetCurrentContext() == nullptr) {
        skipNextText_ = false;
        return;
    }
    if (skipNextText_) {
        skipNextText_ = false;
        return;
    }

    ImGuiIO& io = ImGui::GetIO();
    for (std::size_t index = 0; index < frame.keys.size(); ++index) {
        if (index == 0x70U || index == 0x7AU || index == 0x7BU) {
            continue;
        }
        const ImGuiKey key = imGuiKeyFromVirtualKey(static_cast<int>(index));
        if (key != ImGuiKey_None) {
            io.AddKeyEvent(key, frame.keys[index]);
        }
    }
    for (const char32_t character : frame.text) {
        if (character == U'`' || character == U'~' || character == U'\t' || character == U'\r' ||
            character == U'\n') {
            continue;
        }
        io.AddInputCharacter(character);
    }
#else
    (void)frame;
#endif
}

} // namespace hbn::game
