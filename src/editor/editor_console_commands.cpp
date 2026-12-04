#include <hbn/editor/editor_console_commands.hpp>

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <hbn/editor/editor_command_service.hpp>
#include <hbn/editor/editor_command_stack.hpp>
#include <hbn/editor/editor_scene_snapshot.hpp>
#include <hbn/world/world.hpp>

namespace hbn::editor {

namespace {

std::string joinArguments(const std::span<const std::string_view> args) {
    std::string result;
    for (const std::string_view argument : args) {
        if (!result.empty()) {
            result.push_back(' ');
        }
        result.append(argument);
    }
    return result;
}

} // namespace

struct EditorConsoleCommands::Impl {
    Impl(hbn::diagnostics::ConsoleService& consoleService, EditorCommandService& commandService,
         EditorCommandStack& commandHistory)
        : console(consoleService), service(commandService), history(commandHistory) {}

    hbn::diagnostics::ConsoleResult execute(const std::string_view command,
                                            const std::span<const std::string_view> args) {
        const bool writeCommand = isWriteCommand(command);
        if (writeCommand && context.pieActive && context.pieActive()) {
            return hbn::diagnostics::ConsoleResult{
                false, {}, "stop PIE before running write commands"};
        }

        hbn::World* world = context.activeWorld ? context.activeWorld() : nullptr;
        if (writeCommand && world == nullptr) {
            return hbn::diagnostics::ConsoleResult{false, {}, "no active world"};
        }

        std::vector<std::byte> before;
        if (writeCommand) {
            std::string captureError;
            if (!EditorSceneSnapshot::capture(*world, before, &captureError)) {
                return hbn::diagnostics::ConsoleResult{
                    false, {}, "failed to capture undo snapshot: " + captureError};
            }
        }

        CommandContext commandContext;
        commandContext.world = world;
        commandContext.assets = context.assets ? context.assets() : nullptr;
        commandContext.settings = context.settings ? context.settings() : nullptr;

        const std::string argsJson = joinArguments(args);
        const CommandResult result = service.execute(command, argsJson, commandContext);
        if (!result.ok) {
            std::string error = result.error;
            if (error.empty()) {
                error = result.errorCode.empty() ? "command failed" : result.errorCode;
            }
            return hbn::diagnostics::ConsoleResult{false, result.text, std::move(error)};
        }

        if (writeCommand) {
            std::vector<std::byte> after;
            std::string captureError;
            if (!EditorSceneSnapshot::capture(*world, after, &captureError)) {
                return hbn::diagnostics::ConsoleResult{
                    true, result.text + "\nwarning: undo snapshot failed: " + captureError, {}};
            }

            const auto activeWorld = context.activeWorld;
            history.push(EditorCommand{
                [activeWorld, before = std::move(before)]() {
                    if (hbn::World* target = activeWorld ? activeWorld() : nullptr) {
                        std::string restoreError;
                        (void)EditorSceneSnapshot::restore(before, *target, &restoreError);
                    }
                },
                [activeWorld, after = std::move(after)]() {
                    if (hbn::World* target = activeWorld ? activeWorld() : nullptr) {
                        std::string restoreError;
                        (void)EditorSceneSnapshot::restore(after, *target, &restoreError);
                    }
                }});
        }

        return hbn::diagnostics::ConsoleResult{true, result.text, {}};
    }

    bool isWriteCommand(const std::string_view name) const {
        const auto found = writes.find(name);
        return found != writes.end() && found->second;
    }

    hbn::diagnostics::ConsoleService& console;
    EditorCommandService& service;
    EditorCommandStack& history;
    EditorConsoleCommandContext context;
    std::map<std::string, bool, std::less<>> writes;
    std::vector<std::string> registered;
    bool registeredAll = false;
};

EditorConsoleCommands::EditorConsoleCommands(hbn::diagnostics::ConsoleService& console,
                                             EditorCommandService& service,
                                             EditorCommandStack& history)
    : impl_(std::make_unique<Impl>(console, service, history)) {}

EditorConsoleCommands::~EditorConsoleCommands() {
    if (!impl_) {
        return;
    }
    for (const std::string& name : impl_->registered) {
        impl_->console.unregisterCommand(name);
    }
}

void EditorConsoleCommands::setContext(EditorConsoleCommandContext context) {
    impl_->context = std::move(context);
}

bool EditorConsoleCommands::registerCommands() {
    if (impl_->registeredAll) {
        return true;
    }

    bool allRegistered = true;
    for (const EditorCommandInfo& info : impl_->service.commands()) {
        if (impl_->writes.find(info.name) != impl_->writes.end()) {
            continue;
        }

        hbn::diagnostics::ConsoleCommandDesc desc;
        desc.name = info.name;
        desc.usage = info.name + " <json>";
        desc.help = info.summary;
        desc.category = "editor";
        desc.writes = info.writes;

        const std::string name = info.name;
        const bool registered = impl_->console.registerCommand(
            std::move(desc), [this, name](const std::span<const std::string_view> args) {
                return impl_->execute(name, args);
            });
        if (!registered) {
            allRegistered = false;
            continue;
        }
        impl_->writes.emplace(info.name, info.writes);
        impl_->registered.push_back(info.name);
    }

    impl_->registeredAll = allRegistered;
    return allRegistered;
}

bool EditorConsoleCommands::isWriteCommand(const std::string_view name) const {
    return impl_->isWriteCommand(name);
}

hbn::diagnostics::ConsoleResult
EditorConsoleCommands::execute(const std::string_view command,
                               const std::span<const std::string_view> args) {
    return impl_->execute(command, args);
}

} // namespace hbn::editor
