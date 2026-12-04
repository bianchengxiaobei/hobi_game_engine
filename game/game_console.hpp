#pragma once

#include <hbn/diagnostics/console.hpp>
#include <hbn/input/ui_input_frame.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::game {

class GameConsole {
  public:
    explicit GameConsole(diagnostics::ConsoleService& console);
    ~GameConsole();

    GameConsole(const GameConsole&) = delete;
    GameConsole& operator=(const GameConsole&) = delete;

    void registerRuntimeCommands();
    diagnostics::ConsoleResult execute(std::string_view line);

    bool open() const noexcept;
    void setOpen(bool open);
    void toggle();

    void draw();
    void feedInput(const InputUiFrame& frame);
    void clearEntries();

  private:
    void refreshEntries();
    void submit();

    diagnostics::ConsoleService& console_;
    std::vector<std::string> registeredCommands_;
    std::vector<diagnostics::ConsoleEntry> entries_;
    std::string input_;
    std::string status_;
    std::uint64_t lastSequence_ = 0;
    bool open_ = false;
    bool pendingFocus_ = false;
    bool skipNextText_ = false;
    bool statusError_ = false;
    bool commandsRegistered_ = false;
    bool scrollToBottom_ = true;
};

} // namespace hbn::game
