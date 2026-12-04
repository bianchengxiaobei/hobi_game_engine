#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <sstream>
#include <string>
#include <string_view>

#include <hbn/core/result.hpp>

namespace hbn {

enum class LogLevel : std::uint8_t { Trace = 0, Debug, Info, Warn, Error, Fatal, Off };

struct LogRecord {
    LogLevel level;
    std::string_view category;
    std::string_view message;
};

using LogSink = std::function<void(const LogRecord&)>;
using LogSinkId = std::uint64_t;

struct LogFileOptions {
    std::string path;
    std::size_t maxBytes = 5 * 1024 * 1024;
    std::size_t maxFiles = 5;
};

namespace log {

void setLevel(LogLevel level) noexcept;
LogLevel level() noexcept;
bool enabled(LogLevel level) noexcept;
bool enabled(LogLevel level, std::string_view category) noexcept;

void setCategoryLevel(std::string_view category, LogLevel level);
LogLevel categoryLevel(std::string_view category) noexcept;
void clearCategoryLevel(std::string_view category);

void setSink(LogSink sink);
LogSinkId addSink(LogSink sink);
void removeSink(LogSinkId id);
void write(LogLevel level, std::string_view category, std::string_view message) noexcept;
void flush() noexcept;

Result<void> addFileSink(const LogFileOptions& options);
void removeFileSink() noexcept;

class Message {
  public:
    Message(LogLevel level, std::string_view category);
    Message(const Message&) = delete;
    Message& operator=(const Message&) = delete;
    ~Message();

    template <typename T> Message& operator<<(const T& value) {
        stream_ << value;
        return *this;
    }

  private:
    LogLevel level_;
    std::string category_;
    std::ostringstream stream_;
};

} // namespace log

} // namespace hbn

#define HBN_LOG_TRACE(category) ::hbn::log::Message(::hbn::LogLevel::Trace, (category))
#define HBN_LOG_DEBUG(category) ::hbn::log::Message(::hbn::LogLevel::Debug, (category))
#define HBN_LOG_INFO(category) ::hbn::log::Message(::hbn::LogLevel::Info, (category))
#define HBN_LOG_WARN(category) ::hbn::log::Message(::hbn::LogLevel::Warn, (category))
#define HBN_LOG_ERROR(category) ::hbn::log::Message(::hbn::LogLevel::Error, (category))
#define HBN_LOG_FATAL(category) ::hbn::log::Message(::hbn::LogLevel::Fatal, (category))
