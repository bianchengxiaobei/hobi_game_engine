#include "hbn/world/module_registry.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace hbn {

ModuleRegistry::ModuleRegistry() = default;
ModuleRegistry::~ModuleRegistry() = default;

Result<void> ModuleRegistry::add(std::unique_ptr<IModule> module) {
    if (!module) {
        return Result<void>::failure("cannot add a null module");
    }
    if (!attached_.empty()) {
        return Result<void>::failure("cannot add modules while modules are attached");
    }

    const ModuleDesc& desc = module->desc();
    if (desc.name == nullptr || *desc.name == '\0') {
        return Result<void>::failure("module has no name");
    }
    if (desc.apiVersion != kModuleApiVersion) {
        return Result<void>::failure(std::string("module '") + desc.name + "' has API version " +
                                     std::to_string(desc.apiVersion) + ", expected " +
                                     std::to_string(kModuleApiVersion));
    }
    if (find(desc.name) != nullptr) {
        return Result<void>::failure(std::string("duplicate module name '") + desc.name + "'");
    }

    modules_.push_back(std::move(module));
    return Result<void>::success();
}

Result<void> ModuleRegistry::validate() const {
    const auto order = computeOrder();
    if (!order) {
        return Result<void>::failure(order.error());
    }
    return Result<void>::success();
}

Result<std::vector<std::string>> ModuleRegistry::computeOrder() const {
    struct Node {
        const IModule* module = nullptr;
        bool available = true;
    };

    std::unordered_map<std::string, std::size_t> byName;
    byName.reserve(modules_.size());
    std::vector<Node> nodes;
    nodes.reserve(modules_.size());

    for (const auto& module : modules_) {
        const ModuleDesc& desc = module->desc();
        byName.emplace(desc.name, nodes.size());
        nodes.push_back(Node{module.get(), true});
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (Node& node : nodes) {
            if (!node.available) {
                continue;
            }

            const ModuleDesc& desc = node.module->desc();
            bool unavailable = false;
            if (desc.dependencies != nullptr) {
                for (const char* const* dependency = desc.dependencies; *dependency != nullptr;
                     ++dependency) {
                    const std::string dependencyName = *dependency;
                    if (dependencyName.empty()) {
                        return Result<std::vector<std::string>>::failure(
                            "module '" + std::string(desc.name) + "' has an empty dependency");
                    }

                    const auto dependencyIt = byName.find(dependencyName);
                    if (dependencyIt == byName.end()) {
                        if (desc.optional) {
                            unavailable = true;
                            break;
                        }
                        return Result<std::vector<std::string>>::failure(
                            "module '" + std::string(desc.name) +
                            "' requires missing dependency '" + dependencyName + "'");
                    }

                    if (!nodes[dependencyIt->second].available) {
                        if (desc.optional) {
                            unavailable = true;
                            break;
                        }
                        return Result<std::vector<std::string>>::failure(
                            "module '" + std::string(desc.name) +
                            "' requires unavailable dependency '" + dependencyName + "'");
                    }
                }
            }

            if (unavailable) {
                node.available = false;
                changed = true;
            }
        }
    }

    std::size_t availableCount = 0;
    for (const Node& node : nodes) {
        if (node.available) {
            ++availableCount;
        }
    }

    std::vector<std::size_t> indegree(nodes.size(), 0);
    std::vector<std::vector<std::size_t>> dependents(nodes.size());
    for (std::size_t index = 0; index < nodes.size(); ++index) {
        if (!nodes[index].available) {
            continue;
        }

        const ModuleDesc& desc = nodes[index].module->desc();
        if (desc.dependencies == nullptr) {
            continue;
        }

        for (const char* const* dependency = desc.dependencies; *dependency != nullptr;
             ++dependency) {
            const auto dependencyIt = byName.find(*dependency);
            if (dependencyIt != byName.end() && nodes[dependencyIt->second].available) {
                ++indegree[index];
                dependents[dependencyIt->second].push_back(index);
            }
        }
    }

    std::vector<std::size_t> ready;
    ready.reserve(availableCount);
    for (std::size_t index = 0; index < nodes.size(); ++index) {
        if (nodes[index].available && indegree[index] == 0) {
            ready.push_back(index);
        }
    }

    std::vector<std::string> order;
    order.reserve(availableCount);
    for (std::size_t head = 0; head < ready.size(); ++head) {
        const std::size_t index = ready[head];
        order.push_back(nodes[index].module->desc().name);

        for (const std::size_t dependent : dependents[index]) {
            if (--indegree[dependent] == 0) {
                ready.push_back(dependent);
            }
        }
    }

    if (order.size() != availableCount) {
        for (std::size_t index = 0; index < nodes.size(); ++index) {
            if (nodes[index].available && indegree[index] != 0) {
                return Result<std::vector<std::string>>::failure(
                    "dependency cycle involving module '" +
                    std::string(nodes[index].module->desc().name) + "'");
            }
        }
        return Result<std::vector<std::string>>::failure("dependency cycle detected");
    }

    return Result<std::vector<std::string>>::success(std::move(order));
}

Result<void> ModuleRegistry::attachAll(ModuleContext& context) {
    if (!attached_.empty()) {
        return Result<void>::failure("modules are already attached");
    }

    const auto computed = computeOrder();
    if (!computed) {
        return Result<void>::failure(computed.error());
    }

    order_ = computed.value();
    attached_.clear();
    attached_.reserve(order_.size());

    const auto rollback = [&]() {
        for (auto it = attached_.rbegin(); it != attached_.rend(); ++it) {
            if (IModule* module = find(*it)) {
                module->detach(context);
            }
        }
        attached_.clear();
        order_.clear();
    };

    for (const std::string& name : order_) {
        IModule* module = find(name);
        if (module == nullptr) {
            rollback();
            return Result<void>::failure("module '" + name + "' disappeared during attach");
        }
        if (!module->attach(context)) {
            rollback();
            return Result<void>::failure("module '" + name + "' failed to attach");
        }
        attached_.push_back(name);
    }

    return Result<void>::success();
}

void ModuleRegistry::detachAll(ModuleContext& context) {
    for (auto it = attached_.rbegin(); it != attached_.rend(); ++it) {
        if (IModule* module = find(*it)) {
            module->detach(context);
        }
    }
    attached_.clear();
    order_.clear();
}

bool ModuleRegistry::isAttached(std::string_view name) const noexcept {
    return std::any_of(attached_.begin(), attached_.end(), [name](const std::string& value) {
        return std::string_view(value) == name;
    });
}

std::size_t ModuleRegistry::size() const noexcept { return modules_.size(); }

IModule* ModuleRegistry::find(std::string_view name) noexcept {
    for (const auto& module : modules_) {
        const ModuleDesc& desc = module->desc();
        if (desc.name != nullptr && name == desc.name) {
            return module.get();
        }
    }
    return nullptr;
}

const IModule* ModuleRegistry::find(std::string_view name) const noexcept {
    for (const auto& module : modules_) {
        const ModuleDesc& desc = module->desc();
        if (desc.name != nullptr && name == desc.name) {
            return module.get();
        }
    }
    return nullptr;
}

const std::vector<std::string>& ModuleRegistry::order() const noexcept { return order_; }

const std::vector<std::string>& ModuleRegistry::attached() const noexcept { return attached_; }

} // namespace hbn
