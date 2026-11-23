#include <hbn/core/log.hpp>

#include <atomic>
#include <cstdio>
#include <mutex>
#include <utility>

namespace hbn::log {

namespace {

std::atomic<LogLevel> g_level{LogLevel::Info};
std::mutex g_sinkMutex;
LogSink g_sink;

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

void defaultSink(const LogRecord& record) noexcept {
    std::fprintf(stderr, "[%s] %.*s: %.*s\n", levelName(record.level),
                 static_cast<int>(record.category.size()), record.category.data(),
                 static_cast<int>(record.message.size()), record.message.data());
}

} // namespace

void setLevel(LogLevel level) noexcept { g_level.store(level, std::memory_order_relaxed); }

LogLevel level() noexcept { return g_level.load(std::memory_order_relaxed); }

bool enabled(LogLevel level) noexcept {
    const LogLevel threshold = hbn::log::level();
    if (level == LogLevel::Off || threshold == LogLevel::Off) {
        return false;
    }
    return static_cast<std::uint8_t>(level) >= static_cast<std::uint8_t>(threshold);
}

void setSink(LogSink sink) {
    std::lock_guard lock(g_sinkMutex);
    g_sink = std::move(sink);
}

void write(LogLevel level, std::string_view category, std::string_view message) noexcept {
    if (!enabled(level)) {
        return;
    }

    LogSink sink;
    {
        std::lock_guard lock(g_sinkMutex);
        sink = g_sink;
    }

    const LogRecord record{level, category, message};
    if (sink) {
        sink(record);
    } else {
        defaultSink(record);
    }
}

Message::Message(LogLevel level, std::string_view category) : level_(level), category_(category) {}

Message::~Message() { write(level_, category_, stream_.str()); }

} // namespace hbn::log
