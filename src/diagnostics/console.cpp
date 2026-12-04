#include <hbn/diagnostics/console.hpp>

#include <algorithm>
#include <cctype>
#include <deque>
#include <exception>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::diagnostics {

namespace {

constexpr std::size_t kMaxHistoryEntries = 200;

bool isSpace(const char value) noexcept {
    return std::isspace(static_cast<unsigned char>(value)) != 0;
}

std::string_view trim(const std::string_view text) noexcept {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && isSpace(text[begin])) {
        ++begin;
    }
    while (end > begin && isSpace(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

bool startsWith(const std::string_view text, const std::string_view prefix) noexcept {
    return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0;
}

struct ConsoleBuffer {
    explicit ConsoleBuffer(const std::size_t capacityValue) : capacity(capacityValue) {}

    void append(const ConsoleEntryKind kind, const LogLevel level, const std::string_view category,
                const std::string_view text) {
        std::lock_guard lock(mutex);
        if (capacity == 0) {
            return;
        }
        ConsoleEntry entry;
        entry.sequence = nextSequence++;
        entry.kind = kind;
        entry.level = level;
        entry.category.assign(category);
        entry.text.assign(text);
        entries.push_back(std::move(entry));
        while (entries.size() > capacity) {
            entries.pop_front();
        }
    }

    std::vector<ConsoleEntry> entriesSince(const std::uint64_t sequence) const {
        std::lock_guard lock(mutex);
        std::vector<ConsoleEntry> result;
        result.reserve(entries.size());
        for (const ConsoleEntry& entry : entries) {
            if (entry.sequence > sequence) {
                result.push_back(entry);
            }
        }
        return result;
    }

    void clear() {
        std::lock_guard lock(mutex);
        entries.clear();
    }

    mutable std::mutex mutex;
    std::deque<ConsoleEntry> entries;
    std::uint64_t nextSequence = 1;
    std::size_t capacity = 0;
};

enum class TokenResult : std::uint8_t { None, Ok, Error };

TokenResult readToken(const std::string_view line, std::size_t& position, std::string& out,
                      std::string& error) {
    while (position < line.size() && isSpace(line[position])) {
        ++position;
    }
    if (position >= line.size()) {
        return TokenResult::None;
    }

    out.clear();
    if (line[position] != '"') {
        const std::size_t begin = position;
        while (position < line.size() && !isSpace(line[position])) {
            ++position;
        }
        out.assign(line.substr(begin, position - begin));
        return TokenResult::Ok;
    }

    ++position;
    while (position < line.size()) {
        const char value = line[position++];
        if (value == '"') {
            return TokenResult::Ok;
        }
        if (value == '\\' && position < line.size()) {
            const char escaped = line[position];
            if (escaped == '"' || escaped == '\\') {
                out.push_back(escaped);
                ++position;
                continue;
            }
        }
        out.push_back(value);
    }
    error = "unterminated quoted argument";
    return TokenResult::Error;
}

struct ParsedLine {
    bool ok = false;
    std::vector<std::string> tokens;
    std::string error;
};

ParsedLine parseLine(const std::string_view line) {
    ParsedLine result;
    const std::string_view text = trim(line);
    if (text.empty()) {
        result.error = "empty command";
        return result;
    }

    std::size_t position = 0;
    std::string command;
    if (readToken(text, position, command, result.error) != TokenResult::Ok) {
        if (result.error.empty()) {
            result.error = "empty command";
        }
        return result;
    }
    result.tokens.push_back(std::move(command));

    while (true) {
        while (position < text.size() && isSpace(text[position])) {
            ++position;
        }
        if (position >= text.size()) {
            break;
        }
        if (result.tokens.size() == 1 && (text[position] == '{' || text[position] == '[')) {
            result.tokens.emplace_back(trim(text.substr(position)));
            break;
        }
        std::string argument;
        const TokenResult token = readToken(text, position, argument, result.error);
        if (token == TokenResult::Error) {
            return result;
        }
        if (token == TokenResult::None) {
            break;
        }
        result.tokens.push_back(std::move(argument));
    }

    result.ok = true;
    return result;
}

} // namespace

struct ConsoleService::Impl {
    struct Command {
        ConsoleCommandDesc desc;
        ConsoleHandler handler;
    };

    explicit Impl(const std::size_t capacity) : buffer(std::make_shared<ConsoleBuffer>(capacity)) {}

    std::shared_ptr<ConsoleBuffer> buffer;
    std::map<std::string, Command, std::less<>> commands;
    std::vector<std::string> history;
    LogSinkId sinkId = 0;
};

ConsoleService::ConsoleService(const std::size_t capacity)
    : impl_(std::make_unique<Impl>(capacity)) {
    const std::weak_ptr<ConsoleBuffer> weak = impl_->buffer;
    impl_->sinkId = log::addSink([weak](const LogRecord& record) {
        if (const std::shared_ptr<ConsoleBuffer> buffer = weak.lock()) {
            buffer->append(ConsoleEntryKind::Log, record.level, record.category, record.message);
        }
    });
}

ConsoleService::~ConsoleService() {
    if (impl_) {
        log::removeSink(impl_->sinkId);
    }
}

bool ConsoleService::registerCommand(ConsoleCommandDesc desc, ConsoleHandler handler) {
    const std::string_view name = trim(desc.name);
    if (name.empty() || !handler) {
        return false;
    }
    if (std::any_of(name.begin(), name.end(), isSpace)) {
        return false;
    }
    desc.name = name;
    std::string key = desc.name;

    const auto [found, inserted] =
        impl_->commands.emplace(std::move(key), Impl::Command{std::move(desc), std::move(handler)});
    (void)found;
    return inserted;
}

void ConsoleService::unregisterCommand(const std::string_view name) {
    impl_->commands.erase(std::string(trim(name)));
}

ConsoleResult ConsoleService::execute(const std::string_view line) {
    const std::string_view text = trim(line);
    if (text.empty()) {
        return ConsoleResult{false, {}, "empty command"};
    }

    if (impl_->history.size() >= kMaxHistoryEntries) {
        impl_->history.erase(impl_->history.begin());
    }
    impl_->history.emplace_back(text);
    impl_->buffer->append(ConsoleEntryKind::Input, LogLevel::Info, "console", text);

    const ParsedLine parsed = parseLine(text);
    if (!parsed.ok) {
        impl_->buffer->append(ConsoleEntryKind::Error, LogLevel::Error, "console", parsed.error);
        return ConsoleResult{false, {}, parsed.error};
    }

    const std::string_view command = parsed.tokens.front();
    const auto found = impl_->commands.find(command);
    if (found == impl_->commands.end()) {
        const std::string error = "unknown command: " + std::string(command);
        impl_->buffer->append(ConsoleEntryKind::Error, LogLevel::Error, "console", error);
        return ConsoleResult{false, {}, error};
    }

    std::vector<std::string_view> arguments;
    arguments.reserve(parsed.tokens.size() - 1);
    for (std::size_t index = 1; index < parsed.tokens.size(); ++index) {
        arguments.push_back(parsed.tokens[index]);
    }

    ConsoleResult result;
    try {
        result = found->second.handler(
            std::span<const std::string_view>(arguments.data(), arguments.size()));
    } catch (const std::exception& exception) {
        result = ConsoleResult{
            false, {}, "command '" + std::string(command) + "' failed: " + exception.what()};
    } catch (...) {
        result = ConsoleResult{
            false, {}, "command '" + std::string(command) + "' failed: unknown exception"};
    }

    if (!result.text.empty()) {
        impl_->buffer->append(ConsoleEntryKind::Output, LogLevel::Info, command, result.text);
    }
    if (!result.ok) {
        if (result.error.empty()) {
            result.error = "command '" + std::string(command) + "' failed";
        }
        impl_->buffer->append(ConsoleEntryKind::Error, LogLevel::Error, command, result.error);
    }
    return result;
}

std::vector<ConsoleCommandDesc> ConsoleService::commands(const std::string_view prefix) const {
    std::vector<ConsoleCommandDesc> result;
    auto found = prefix.empty() ? impl_->commands.begin() : impl_->commands.lower_bound(prefix);
    for (; found != impl_->commands.end(); ++found) {
        if (!startsWith(found->first, prefix)) {
            break;
        }
        result.push_back(found->second.desc);
    }
    return result;
}

std::vector<std::string> ConsoleService::history() const { return impl_->history; }

void ConsoleService::clearHistory() { impl_->history.clear(); }

std::vector<ConsoleEntry> ConsoleService::entriesSince(const std::uint64_t sequence) const {
    return impl_->buffer->entriesSince(sequence);
}

void ConsoleService::clearEntries() { impl_->buffer->clear(); }

} // namespace hbn::diagnostics
