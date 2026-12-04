#include <hbn/core/log.hpp>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <exception>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <spdlog/logger.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

namespace hbn::log {

namespace {

std::atomic<LogLevel> g_level{LogLevel::Info};
std::mutex g_sinkMutex;
LogSink g_sink;
std::map<LogSinkId, LogSink> g_sinks;
LogSinkId g_nextSinkId = 1;

std::mutex g_loggerMutex;
std::shared_ptr<spdlog::sinks::sink> g_consoleSink;
std::shared_ptr<spdlog::sinks::sink> g_fileSink;
std::unordered_map<std::string, std::shared_ptr<spdlog::logger>> g_loggers;
std::map<std::string, LogLevel, std::less<>> g_categoryLevels;

const char* levelName(LogLevel level) noexcept {
    switch (level) {
    case LogLevel::Trace:
        return "trace";
    case LogLevel::Debug:
        return "debug";
    case LogLevel::Info:
        return "info";
    case LogLevel::Warn:
        return "warn";
    case LogLevel::Error:
        return "error";
    case LogLevel::Fatal:
        return "fatal";
    case LogLevel::Off:
        return "off";
    }
    return "unknown";
}

spdlog::level::level_enum toSpdlog(LogLevel level) noexcept {
    switch (level) {
    case LogLevel::Trace:
        return spdlog::level::trace;
    case LogLevel::Debug:
        return spdlog::level::debug;
    case LogLevel::Info:
        return spdlog::level::info;
    case LogLevel::Warn:
        return spdlog::level::warn;
    case LogLevel::Error:
        return spdlog::level::err;
    case LogLevel::Fatal:
        return spdlog::level::critical;
    case LogLevel::Off:
        return spdlog::level::off;
    }
    return spdlog::level::off;
}

void defaultSink(const LogRecord& record) noexcept {
    std::fprintf(stderr, "[%s] %.*s: %.*s\n", levelName(record.level),
                 static_cast<int>(record.category.size()), record.category.data(),
                 static_cast<int>(record.message.size()), record.message.data());
}

LogLevel thresholdForLocked(std::string_view category) noexcept {
    const auto found = g_categoryLevels.find(category);
    if (found != g_categoryLevels.end()) {
        return found->second;
    }
    return g_level.load(std::memory_order_relaxed);
}
bool levelEnabled(LogLevel level, LogLevel threshold) noexcept {
    if (level == LogLevel::Off || threshold == LogLevel::Off) {
        return false;
    }
    return static_cast<std::uint8_t>(level) >= static_cast<std::uint8_t>(threshold);
}

void ensureConsoleSinkLocked() {
    if (g_consoleSink) {
        return;
    }
    g_consoleSink = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
    g_consoleSink->set_pattern("[%l] %n: %v");
}

std::shared_ptr<spdlog::logger> loggerForLocked(std::string_view category) {
    const auto found = g_loggers.find(std::string(category));
    if (found != g_loggers.end()) {
        return found->second;
    }

    ensureConsoleSinkLocked();
    std::vector<spdlog::sink_ptr> sinks;
    sinks.push_back(g_consoleSink);
    if (g_fileSink) {
        sinks.push_back(g_fileSink);
    }

    const std::string name(category);
    auto logger = std::make_shared<spdlog::logger>(name, sinks.begin(), sinks.end());
    logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] [%n] %v");
    logger->set_level(toSpdlog(thresholdForLocked(category)));
    logger->flush_on(spdlog::level::err);
    g_loggers.emplace(name, logger);
    return logger;
}

void removeFileSinkLocked() noexcept {
    if (!g_fileSink) {
        return;
    }
    for (auto& entry : g_loggers) {
        auto& sinks = entry.second->sinks();
        sinks.erase(std::remove(sinks.begin(), sinks.end(), g_fileSink), sinks.end());
    }
    g_fileSink.reset();
}

} // namespace

void setLevel(LogLevel level) noexcept {
    g_level.store(level, std::memory_order_relaxed);
    std::lock_guard lock(g_loggerMutex);
    for (auto& entry : g_loggers) {
        if (g_categoryLevels.find(entry.first) == g_categoryLevels.end()) {
            entry.second->set_level(toSpdlog(level));
        }
    }
}

LogLevel level() noexcept { return g_level.load(std::memory_order_relaxed); }

bool enabled(LogLevel level) noexcept { return levelEnabled(level, hbn::log::level()); }

bool enabled(LogLevel level, std::string_view category) noexcept {
    std::lock_guard lock(g_loggerMutex);
    return levelEnabled(level, thresholdForLocked(category));
}

void setCategoryLevel(std::string_view category, LogLevel level) {
    std::lock_guard lock(g_loggerMutex);
    g_categoryLevels.insert_or_assign(std::string(category), level);
    const auto found = g_loggers.find(std::string(category));
    if (found != g_loggers.end()) {
        found->second->set_level(toSpdlog(level));
    }
}

LogLevel categoryLevel(std::string_view category) noexcept {
    std::lock_guard lock(g_loggerMutex);
    return thresholdForLocked(category);
}

void clearCategoryLevel(std::string_view category) {
    std::lock_guard lock(g_loggerMutex);
    g_categoryLevels.erase(std::string(category));
    const auto found = g_loggers.find(std::string(category));
    if (found != g_loggers.end()) {
        found->second->set_level(toSpdlog(g_level.load(std::memory_order_relaxed)));
    }
}

void setSink(LogSink sink) {
    std::lock_guard lock(g_sinkMutex);
    g_sink = std::move(sink);
}

LogSinkId addSink(LogSink sink) {
    if (!sink) {
        return 0;
    }
    std::lock_guard lock(g_sinkMutex);
    const LogSinkId id = g_nextSinkId++;
    g_sinks.emplace(id, std::move(sink));
    return id;
}

void removeSink(LogSinkId id) {
    if (id == 0) {
        return;
    }
    std::lock_guard lock(g_sinkMutex);
    g_sinks.erase(id);
}

void write(LogLevel level, std::string_view category, std::string_view message) noexcept {
    if (!enabled(level, category)) {
        return;
    }

    std::vector<LogSink> sinks;
    LogSink sink;
    try {
        std::lock_guard lock(g_sinkMutex);
        sinks.reserve(g_sinks.size());
        for (const auto& entry : g_sinks) {
            sinks.push_back(entry.second);
        }
        sink = g_sink;
    } catch (...) {
        return;
    }
    const LogRecord record{level, category, message};
    for (const LogSink& additional : sinks) {
        try {
            additional(record);
        } catch (...) {
        }
    }
    if (sink) {
        try {
            sink(record);
        } catch (...) {
        }
        return;
    }

    try {
        std::lock_guard lock(g_loggerMutex);
        loggerForLocked(category)->log(toSpdlog(level), message);
    } catch (...) {
        defaultSink(record);
    }
}

void flush() noexcept {
    try {
        std::lock_guard lock(g_loggerMutex);
        for (auto& entry : g_loggers) {
            entry.second->flush();
        }
    } catch (...) {
    }
}

Result<void> addFileSink(const LogFileOptions& options) {
    if (options.path.empty()) {
        return Result<void>::failure("log file path is empty");
    }
    if (options.maxBytes == 0 || options.maxFiles == 0) {
        return Result<void>::failure("log rotation limits must be non-zero");
    }

    try {
        auto fileSink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
            options.path, options.maxBytes, options.maxFiles);
        fileSink->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] [%n] %v");

        std::lock_guard lock(g_loggerMutex);
        removeFileSinkLocked();
        g_fileSink = fileSink;
        for (auto& entry : g_loggers) {
            entry.second->sinks().push_back(fileSink);
        }
        return Result<void>::success();
    } catch (const std::exception& error) {
        {
            std::lock_guard lock(g_loggerMutex);
            removeFileSinkLocked();
        }
        return Result<void>::failure(std::string("failed to open log file: ") + error.what());
    }
}

void removeFileSink() noexcept {
    std::lock_guard lock(g_loggerMutex);
    removeFileSinkLocked();
}

Message::Message(LogLevel level, std::string_view category) : level_(level), category_(category) {}

Message::~Message() { write(level_, category_, stream_.str()); }

} // namespace hbn::log
