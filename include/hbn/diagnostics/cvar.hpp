#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::diagnostics {

enum class CvarType : std::uint8_t { Bool, Int, Float, String };

struct CvarDesc {
    std::string name;
    CvarType type = CvarType::Bool;
    std::string defaultValue;
    std::string description;
    bool readOnly = false;
    bool archive = false;
};

struct CvarInfo {
    std::string name;
    CvarType type = CvarType::Bool;
    std::string value;
    std::string defaultValue;
    std::string description;
    bool readOnly = false;
    bool archive = false;
};

using ListenerId = std::uint64_t;

class CvarRegistry {
  public:
    CvarRegistry();
    ~CvarRegistry();

    CvarRegistry(CvarRegistry&&) noexcept;
    CvarRegistry& operator=(CvarRegistry&&) noexcept;
    CvarRegistry(const CvarRegistry&) = delete;
    CvarRegistry& operator=(const CvarRegistry&) = delete;

    bool define(const CvarDesc& desc, std::string* error = nullptr);
    bool set(std::string_view name, std::string_view value, std::string* error = nullptr);
    bool reset(std::string_view name);
    std::optional<CvarInfo> find(std::string_view name) const;
    std::vector<CvarInfo> list(std::string_view prefix = {}) const;

    ListenerId addListener(std::string_view name, std::function<void(const CvarInfo&)> fn);
    void removeListener(ListenerId id);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace hbn::diagnostics
