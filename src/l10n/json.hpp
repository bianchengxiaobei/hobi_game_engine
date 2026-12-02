#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace hbn::l10n::detail {

struct JsonValue {
    enum class Type : unsigned char {
        Null = 0,
        Bool,
        Number,
        String,
        Array,
        Object,
    };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<JsonValue> array;
    std::vector<std::pair<std::string, JsonValue>> object;

    const JsonValue* find(std::string_view key) const noexcept {
        for (const auto& member : object) {
            if (member.first == key) {
                return &member.second;
            }
        }
        return nullptr;
    }
};

bool parseJson(std::string_view text, JsonValue& out, std::string* error = nullptr);

} // namespace hbn::l10n::detail