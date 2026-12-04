#include <hbn/asset_import/asset_import.hpp>

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)
#include "parcel/import/import_db.hpp"
#endif

namespace hbn::asset_import {
namespace {

std::string NormalizeSourcePath(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    bool previous_slash = false;
    for (char value : text) {
        const char character = value == '\\' ? '/' : value;
        if (character == '/' && previous_slash) {
            continue;
        }
        result.push_back(character);
        previous_slash = character == '/';
    }
    while (result.starts_with("./")) {
        result.erase(0, 2);
    }
    return result == "." ? std::string{} : result;
}

void SortUnique(std::vector<std::string>* values) {
    std::sort(values->begin(), values->end());
    values->erase(std::unique(values->begin(), values->end()), values->end());
}

void DetectCycles(DependencyGraph* graph) {
    std::map<std::string, int> index;
    std::map<std::string, int> low;
    std::set<std::string> on_stack;
    std::vector<std::string> stack;
    int next_index = 0;

    std::function<void(const std::string&)> visit = [&](const std::string& source) {
        index[source] = next_index;
        low[source] = next_index;
        ++next_index;
        stack.push_back(source);
        on_stack.insert(source);

        const auto found = graph->dependencies.find(source);
        if (found != graph->dependencies.end()) {
            for (const std::string& dependency : found->second) {
                if (index.find(dependency) == index.end()) {
                    visit(dependency);
                    low[source] = std::min(low[source], low[dependency]);
                } else if (on_stack.contains(dependency)) {
                    low[source] = std::min(low[source], index[dependency]);
                }
            }
        }

        if (low[source] != index[source]) {
            return;
        }

        std::vector<std::string> component;
        while (!stack.empty()) {
            std::string member = std::move(stack.back());
            stack.pop_back();
            on_stack.erase(member);
            component.push_back(member);
            if (member == source) {
                break;
            }
        }

        bool self_loop = false;
        if (component.size() == 1 && found != graph->dependencies.end()) {
            self_loop = std::find(found->second.begin(), found->second.end(), component.front()) !=
                        found->second.end();
        }
        if (component.size() > 1 || self_loop) {
            std::sort(component.begin(), component.end());
            graph->cycles.push_back(std::move(component));
        }
    };

    for (const std::string& source : graph->sources) {
        if (index.find(source) == index.end()) {
            visit(source);
        }
    }

    std::sort(graph->cycles.begin(), graph->cycles.end());
    graph->cycles.erase(std::unique(graph->cycles.begin(), graph->cycles.end()),
                        graph->cycles.end());
}

std::vector<std::string> Closure(const std::map<std::string, std::vector<std::string>>& edges,
                                 std::string_view source) {
    const std::string start = NormalizeSourcePath(source);
    const auto found = edges.find(start);
    if (found == edges.end()) {
        return {};
    }

    std::vector<std::string> result;
    std::set<std::string> visited{start};
    std::vector<std::string> pending = found->second;
    while (!pending.empty()) {
        const std::string current = std::move(pending.back());
        pending.pop_back();
        if (!visited.insert(current).second) {
            continue;
        }
        result.push_back(current);
        const auto next = edges.find(current);
        if (next != edges.end()) {
            pending.insert(pending.end(), next->second.begin(), next->second.end());
        }
    }

    std::sort(result.begin(), result.end());
    return result;
}

} // namespace

DependencyGraph buildDependencyGraph(const std::vector<SourceDependencies>& sources) {
    DependencyGraph graph;
    std::map<std::string, std::string> owners;
    struct PendingEdges {
        std::string source;
        std::vector<std::string> dependencies;
    };
    std::vector<PendingEdges> pending;

    for (const SourceDependencies& record : sources) {
        const std::string source = NormalizeSourcePath(record.source);
        if (source.empty()) {
            graph.error = "dependency source path is empty";
            return graph;
        }
        graph.dependencies.try_emplace(source);
        for (const std::string& output : record.outputs) {
            if (output.empty()) {
                graph.error = "output GUID is empty for source: " + source;
                return graph;
            }
            const auto [found, inserted] = owners.emplace(output, source);
            if (!inserted && found->second != source) {
                graph.error = "output GUID " + output + " is owned by both " + found->second +
                              " and " + source;
                return graph;
            }
        }
        pending.push_back({source, record.dependencies});
    }

    for (const PendingEdges& record : pending) {
        for (const std::string& dependency : record.dependencies) {
            if (dependency.empty()) {
                graph.error = "dependency GUID is empty for source: " + record.source;
                return graph;
            }
            const auto owner = owners.find(dependency);
            if (owner == owners.end()) {
                graph.unresolved.push_back({record.source, dependency});
                continue;
            }
            graph.dependencies[record.source].push_back(owner->second);
        }
    }

    for (auto& [source, dependencies] : graph.dependencies) {
        SortUnique(&dependencies);
        graph.dependents.try_emplace(source);
        graph.sources.push_back(source);
    }
    for (const auto& [source, dependencies] : graph.dependencies) {
        for (const std::string& dependency : dependencies) {
            graph.dependents[dependency].push_back(source);
        }
    }
    for (auto& entry : graph.dependents) {
        SortUnique(&entry.second);
    }

    std::sort(graph.unresolved.begin(), graph.unresolved.end(),
              [](const UnresolvedDependency& lhs, const UnresolvedDependency& rhs) {
                  if (lhs.source != rhs.source) {
                      return lhs.source < rhs.source;
                  }
                  return lhs.guid < rhs.guid;
              });
    graph.unresolved.erase(
        std::unique(graph.unresolved.begin(), graph.unresolved.end(),
                    [](const UnresolvedDependency& lhs, const UnresolvedDependency& rhs) {
                        return lhs.source == rhs.source && lhs.guid == rhs.guid;
                    }),
        graph.unresolved.end());
    DetectCycles(&graph);
    return graph;
}

#if defined(HBN_ASSET_IMPORT_HAS_PARCEL)

DependencyGraph loadDependencyGraph(std::string_view importDbPath) {
    DependencyGraph graph;
    if (importDbPath.empty()) {
        graph.error = "import database path is empty";
        return graph;
    }

    auto database = parcel::import::LoadImportDB(importDbPath);
    if (!database) {
        graph.error = "failed to load import database: " + database.GetError().ToString();
        return graph;
    }

    std::vector<SourceDependencies> sources;
    sources.reserve(database.Value().records.size());
    for (const parcel::import::ImportDBRecord& record : database.Value().records) {
        SourceDependencies entry;
        entry.source = record.source_path;
        entry.outputs.reserve(record.outputs.size());
        for (const parcel::import::ImportDBOutput& output : record.outputs) {
            entry.outputs.push_back(output.guid.ToHex());
        }
        entry.dependencies.reserve(record.dependencies.size());
        for (const parcel::import::ImportDBDependency& dependency : record.dependencies) {
            entry.dependencies.push_back(dependency.guid.ToHex());
        }
        sources.push_back(std::move(entry));
    }
    return buildDependencyGraph(sources);
}

#else

DependencyGraph loadDependencyGraph(std::string_view) {
    DependencyGraph graph;
    graph.error = "asset dependency graph requires the Parcel backend";
    return graph;
}

#endif

std::vector<std::string> directDependencies(const DependencyGraph& graph, std::string_view source) {
    const auto found = graph.dependencies.find(NormalizeSourcePath(source));
    return found == graph.dependencies.end() ? std::vector<std::string>{} : found->second;
}

std::vector<std::string> transitiveDependencies(const DependencyGraph& graph,
                                                std::string_view source) {
    return Closure(graph.dependencies, source);
}

std::vector<std::string> affectedSources(const DependencyGraph& graph, std::string_view source) {
    return Closure(graph.dependents, source);
}

} // namespace hbn::asset_import
