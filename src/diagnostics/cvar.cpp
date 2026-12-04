#include <hbn/diagnostics/cvar.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::diagnostics {

namespace {

enum class ParseError : std::uint8_t { None, Invalid, OutOfRange };

const char* typeName(const CvarType type) noexcept {
    switch (type) {
    case CvarType::Bool:
        return "bool";
    case CvarType::Int:
        return "integer";
    case CvarType::Float:
        return "float";
    case CvarType::String:
        return "string";
    }
    return "value";
}

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

ParseError parseValue(const CvarType type, const std::string_view text, std::string& out) {
    switch (type) {
    case CvarType::Bool: {
        std::string lowered;
        lowered.resize(text.size());
        std::transform(text.begin(), text.end(), lowered.begin(), [](const unsigned char value) {
            return static_cast<char>(std::tolower(value));
        });
        if (lowered == "true" || lowered == "1" || lowered == "on") {
            out = "true";
            return ParseError::None;
        }
        if (lowered == "false" || lowered == "0" || lowered == "off") {
            out = "false";
            return ParseError::None;
        }
        return ParseError::Invalid;
    }
    case CvarType::Int: {
        const char* const first = text.data();
        const char* const last = first + text.size();
        std::int64_t value = 0;
        const auto result = std::from_chars(first, last, value);
        if (result.ec == std::errc::result_out_of_range) {
            return ParseError::OutOfRange;
        }
        if (result.ec != std::errc{} || result.ptr != last) {
            return ParseError::Invalid;
        }
        out = std::to_string(value);
        return ParseError::None;
    }
    case CvarType::Float: {
        const char* const first = text.data();
        const char* const last = first + text.size();
        float value = 0.0F;
        const auto result = std::from_chars(first, last, value, std::chars_format::general);
        if (result.ec == std::errc::result_out_of_range) {
            return ParseError::OutOfRange;
        }
        if (result.ec != std::errc{} || result.ptr != last) {
            return ParseError::Invalid;
        }
        if (!std::isfinite(value)) {
            return ParseError::OutOfRange;
        }
        char buffer[64] = {};
        const auto converted =
            std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::general);
        if (converted.ec != std::errc{}) {
            return ParseError::OutOfRange;
        }
        out.assign(buffer, converted.ptr);
        return ParseError::None;
    }
    case CvarType::String:
        out.assign(text);
        return ParseError::None;
    }
    return ParseError::Invalid;
}

bool parseFailure(std::string* error, const std::string_view name, const CvarType type,
                  const ParseError parseError, const bool defaultValue) {
    if (parseError == ParseError::OutOfRange) {
        return fail(error, "cvar '" + std::string(name) + "' " +
                               (defaultValue ? "default value" : "value") + " is out of range");
    }
    std::string message = "cvar '" + std::string(name) + "' ";
    if (defaultValue) {
        message += "has an invalid default value (expected ";
        message += typeName(type);
        message += ")";
    } else {
        message += "expects ";
        message += typeName(type);
        message += " value";
    }
    return fail(error, std::move(message));
}

} // namespace

struct CvarRegistry::Impl {
    struct Entry {
        CvarDesc desc;
        std::string value;
    };

    struct Listener {
        std::string name;
        std::function<void(const CvarInfo&)> callback;
    };

    std::map<std::string, Entry, std::less<>> entries;
    std::map<ListenerId, Listener> listeners;
    ListenerId nextListenerId = 1;

    CvarInfo info(const Entry& entry) const {
        CvarInfo result;
        result.name = entry.desc.name;
        result.type = entry.desc.type;
        result.value = entry.value;
        result.defaultValue = entry.desc.defaultValue;
        result.description = entry.desc.description;
        result.readOnly = entry.desc.readOnly;
        result.archive = entry.desc.archive;
        return result;
    }

    void notify(const std::string& name) {
        const auto found = entries.find(name);
        if (found == entries.end()) {
            return;
        }
        const CvarInfo changed = info(found->second);
        std::vector<std::function<void(const CvarInfo&)>> callbacks;
        callbacks.reserve(listeners.size());
        for (const auto& [id, listener] : listeners) {
            (void)id;
            if (listener.name == name) {
                callbacks.push_back(listener.callback);
            }
        }
        for (const auto& callback : callbacks) {
            callback(changed);
        }
    }
};

CvarRegistry::CvarRegistry() : impl_(std::make_unique<Impl>()) {}

CvarRegistry::~CvarRegistry() = default;

CvarRegistry::CvarRegistry(CvarRegistry&&) noexcept = default;

CvarRegistry& CvarRegistry::operator=(CvarRegistry&&) noexcept = default;

bool CvarRegistry::define(const CvarDesc& desc, std::string* error) {
    if (desc.name.empty()) {
        return fail(error, "cvar name is empty");
    }
    if (impl_->entries.find(desc.name) != impl_->entries.end()) {
        return fail(error, "cvar '" + desc.name + "' is already defined");
    }

    std::string value;
    const ParseError parsed = parseValue(desc.type, desc.defaultValue, value);
    if (parsed != ParseError::None) {
        return parseFailure(error, desc.name, desc.type, parsed, true);
    }

    Impl::Entry entry;
    entry.desc = desc;
    entry.desc.defaultValue = value;
    entry.value = std::move(value);
    impl_->entries.emplace(desc.name, std::move(entry));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool CvarRegistry::set(const std::string_view name, const std::string_view value,
                       std::string* error) {
    const auto found = impl_->entries.find(name);
    if (found == impl_->entries.end()) {
        return fail(error, "unknown cvar '" + std::string(name) + "'");
    }
    if (found->second.desc.readOnly) {
        return fail(error, "cvar '" + std::string(name) + "' is read-only");
    }

    std::string parsed;
    const ParseError parseError = parseValue(found->second.desc.type, value, parsed);
    if (parseError != ParseError::None) {
        return parseFailure(error, name, found->second.desc.type, parseError, false);
    }
    if (found->second.value == parsed) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }

    found->second.value = std::move(parsed);
    impl_->notify(std::string(name));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool CvarRegistry::reset(const std::string_view name) {
    const auto found = impl_->entries.find(name);
    if (found == impl_->entries.end() || found->second.desc.readOnly) {
        return false;
    }
    if (found->second.value == found->second.desc.defaultValue) {
        return true;
    }
    found->second.value = found->second.desc.defaultValue;
    impl_->notify(std::string(name));
    return true;
}

std::optional<CvarInfo> CvarRegistry::find(const std::string_view name) const {
    const auto found = impl_->entries.find(name);
    if (found == impl_->entries.end()) {
        return std::nullopt;
    }
    return impl_->info(found->second);
}

std::vector<CvarInfo> CvarRegistry::list(const std::string_view prefix) const {
    std::vector<CvarInfo> result;
    auto found = prefix.empty() ? impl_->entries.begin() : impl_->entries.lower_bound(prefix);
    for (; found != impl_->entries.end(); ++found) {
        if (!prefix.empty() && (found->first.size() < prefix.size() ||
                                found->first.compare(0, prefix.size(), prefix) != 0)) {
            break;
        }
        result.push_back(impl_->info(found->second));
    }
    return result;
}

ListenerId CvarRegistry::addListener(const std::string_view name,
                                     std::function<void(const CvarInfo&)> fn) {
    if (!fn || impl_->entries.find(name) == impl_->entries.end()) {
        return 0;
    }
    const ListenerId id = impl_->nextListenerId++;
    impl_->listeners.emplace(id, Impl::Listener{std::string(name), std::move(fn)});
    return id;
}

void CvarRegistry::removeListener(const ListenerId id) {
    if (id == 0) {
        return;
    }
    impl_->listeners.erase(id);
}

} // namespace hbn::diagnostics
