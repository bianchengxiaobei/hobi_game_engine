#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/log.hpp>

namespace hbn::diagnostics {

struct ConsoleCommandDesc {
    std::string name;
    std::string usage;
    std::string help;
    std::string category;
    bool writes = false;
};

struct ConsoleResult {
    bool ok = false;
    std::string text;
    std::string error;
};

enum class ConsoleEntryKind : std::uint8_t { Input, Output, Error, Log };

struct ConsoleEntry {
    std::uint64_t sequence = 0;
    ConsoleEntryKind kind = ConsoleEntryKind::Output;
    LogLevel level = LogLevel::Info;
    std::string category;
    std::string text;
};

using ConsoleHandler = std::function<ConsoleResult(std::span<const std::string_view> args)>;

class ConsoleService {
  public:
    explicit ConsoleService(std::size_t capacity = 2000);
    ~ConsoleService();

    ConsoleService(const ConsoleService&) = delete;
    ConsoleService& operator=(const ConsoleService&) = delete;

    bool registerCommand(ConsoleCommandDesc desc, ConsoleHandler handler);
    void unregisterCommand(std::string_view name);
    ConsoleResult execute(std::string_view line);
    std::vector<ConsoleCommandDesc> commands(std::string_view prefix = {}) const;
    std::vector<std::string> history() const;
    void clearHistory();
    std::vector<ConsoleEntry> entriesSince(std::uint64_t sequence) const;
    void clearEntries();

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::diagnostics
