#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <hbn/core/result.hpp>
#include <hbn/world/module.hpp>

namespace hbn {

class ModuleRegistry {
  public:
    ModuleRegistry();
    ~ModuleRegistry();

    ModuleRegistry(const ModuleRegistry&) = delete;
    ModuleRegistry& operator=(const ModuleRegistry&) = delete;
    ModuleRegistry(ModuleRegistry&&) = delete;
    ModuleRegistry& operator=(ModuleRegistry&&) = delete;

    Result<void> add(std::unique_ptr<IModule> module);
    Result<void> validate() const;

    Result<void> attachAll(ModuleContext& context);
    void detachAll(ModuleContext& context);

    bool isAttached(std::string_view name) const noexcept;
    std::size_t size() const noexcept;

    IModule* find(std::string_view name) noexcept;
    const IModule* find(std::string_view name) const noexcept;

    const std::vector<std::string>& order() const noexcept;
    const std::vector<std::string>& attached() const noexcept;

  private:
    Result<std::vector<std::string>> computeOrder() const;

    std::vector<std::unique_ptr<IModule>> modules_;
    std::vector<std::string> attached_;
    std::vector<std::string> order_;
};

} // namespace hbn
