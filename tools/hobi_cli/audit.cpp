#include "audit.hpp"

#include <chrono>
#include <cstdio>
#include <ctime>
#include <system_error>
#include <utility>

namespace hobi::cli {
namespace {

std::string utcTimestamp() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm value{};
#if defined(_WIN32)
    gmtime_s(&value, &seconds);
#else
    gmtime_r(&seconds, &value);
#endif
    char date[24]{};
    std::strftime(date, sizeof(date), "%Y-%m-%dT%H:%M:%S", &value);
    const auto milliseconds =
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
    char result[32]{};
    std::snprintf(result, sizeof(result), "%s.%03lldZ", date,
                  static_cast<long long>(milliseconds.count()));
    return result;
}

void setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

} // namespace

bool AuditLog::open(const std::filesystem::path& path, std::string* error) {
    if (path.empty()) {
        setError(error, "audit log path is empty");
        return false;
    }

    const std::filesystem::path parent = path.parent_path();
    if (!parent.empty()) {
        std::error_code code;
        std::filesystem::create_directories(parent, code);
        if (code) {
            setError(error, "cannot create audit log directory " + parent.string() + ": " +
                                code.message());
            return false;
        }
    }

    stream_.open(path, std::ios::binary | std::ios::app);
    if (!stream_) {
        setError(error, "cannot open audit log " + path.string());
        return false;
    }
    return true;
}

bool AuditLog::write(const std::string_view command, const std::vector<std::string>& argv,
                     const Options& options, const Response& response,
                     const std::int64_t durationMs, const std::string_view cwd,
                     std::string* error) {
    if (!stream_.is_open()) {
        setError(error, "audit log is not open");
        return false;
    }

    JsonValue record = makeObject();
    addMember(record, "schema", makeNumber(1));
    addMember(record, "time", makeString(utcTimestamp()));
    addMember(record, "command", makeString(std::string(command)));
    addMember(record, "cwd", makeString(std::string(cwd)));
    addMember(record, "durationMs", makeNumber(static_cast<double>(durationMs)));
    addMember(record, "ok", makeBool(response.ok));
    addMember(record, "exitCode", makeNumber(response.exitCode));

    JsonValue argvValue = makeArray();
    argvValue.array_value.reserve(argv.size());
    for (const std::string& argument : argv) {
        addElement(argvValue, makeString(argument));
    }
    addMember(record, "argv", std::move(argvValue));

    JsonValue arguments = makeObject();
    JsonValue positionals = makeArray();
    positionals.array_value.reserve(options.positionals.size());
    for (const std::string& argument : options.positionals) {
        addElement(positionals, makeString(argument));
    }
    addMember(arguments, "positionals", std::move(positionals));

    JsonValue values = makeObject();
    for (const auto& [key, value] : options.values) {
        addMember(values, key, makeString(value));
    }
    addMember(arguments, "values", std::move(values));

    JsonValue flags = makeArray();
    for (const std::string& flag : options.flags) {
        addElement(flags, makeString(flag));
    }
    addMember(arguments, "flags", std::move(flags));
    addMember(record, "arguments", std::move(arguments));

    addMember(record, "result", response.json);
    stream_ << serialize(record) << '\n';
    stream_.flush();
    if (!stream_) {
        setError(error, "failed to write audit log");
        return false;
    }
    return true;
}

} // namespace hobi::cli
