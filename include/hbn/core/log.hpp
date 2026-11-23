#pragma once

#include <cstdint>
#include <functional>
#include <sstream>
#include <string>
#include <string_view>

namespace hbn {

enum class LogLevel : std::uint8_t { Trace = 0, Debug, Info, Warn, Error, Fatal, Off };

struct LogRecord {
    LogLevel level;
    std::string_view category;
    std::string_view message;
};

using LogSink = std::function<void(const LogRecord&)>;

namespace log {

void setLevel(LogLevel level) noexcept;
LogLevel level() noexcept;
bool enabled(LogLevel level) noexcept;

void setSink(LogSink sink);
void write(LogLevel level, std::string_view category, std::string_view message) noexcept;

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
