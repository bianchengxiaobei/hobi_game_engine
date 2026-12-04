#include <hbn/editor/editor_variant.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>

namespace hbn::editor {
namespace {

bool setError(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

bool validName(const std::string_view name) {
    if (name.empty() || name.size() > 64U) {
        return false;
    }
    return std::all_of(name.begin(), name.end(), [](const char character) {
        return std::isalnum(static_cast<unsigned char>(character)) != 0 || character == '_' ||
               character == '.' || character == '-';
    });
}

bool validMember(const std::string_view member) {
    if (member.empty() || member.find(':') != std::string_view::npos || member.front() == '/' ||
        member.front() == '\\') {
        return false;
    }
    const std::filesystem::path path(member);
    if (path.is_absolute()) {
        return false;
    }
    for (const std::filesystem::path& component : path) {
        if (component == "..") {
            return false;
        }
    }
    return true;
}

} // namespace

void EditorVariantDocument::reset(std::vector<std::string> variants,
                                  const std::map<std::string, std::vector<std::string>>& groups) {
    variants_ = std::move(variants);
    groups_.clear();
    groups_.reserve(groups.size());
    for (const auto& [name, members] : groups) {
        groups_.push_back(EditorVariantGroup{name, members});
    }
    dirty_ = false;
}

bool EditorVariantDocument::addVariant(std::string name, std::string* error) {
    if (!validName(name)) {
        return setError(error, "variant name must match [A-Za-z0-9_.-]{1,64}");
    }
    if (std::find(variants_.begin(), variants_.end(), name) != variants_.end()) {
        return setError(error, "variant already exists: " + name);
    }
    variants_.push_back(std::move(name));
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVariantDocument::removeVariant(const std::string_view name, std::string* error) {
    const auto found = std::find(variants_.begin(), variants_.end(), name);
    if (found == variants_.end()) {
        return setError(error, "variant is not present: " + std::string(name));
    }
    variants_.erase(found);
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVariantDocument::copyVariant(const std::string_view source, std::string name,
                                        std::string* error) {
    if (!validName(name)) {
        return setError(error, "variant name must match [A-Za-z0-9_.-]{1,64}");
    }
    if (source != "default" &&
        std::find(variants_.begin(), variants_.end(), source) == variants_.end()) {
        return setError(error, "source variant is not present: " + std::string(source));
    }
    if (source == name) {
        return setError(error, "copied variant name must differ from the source");
    }
    if (std::find(variants_.begin(), variants_.end(), name) != variants_.end()) {
        return setError(error, "variant already exists: " + name);
    }
    variants_.push_back(std::move(name));
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVariantDocument::addGroup(std::string name, std::string* error) {
    if (!validName(name)) {
        return setError(error, "group name must match [A-Za-z0-9_.-]{1,64}");
    }
    if (findGroup(name) != nullptr) {
        return setError(error, "variant group already exists: " + name);
    }
    groups_.push_back(EditorVariantGroup{std::move(name), {}});
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVariantDocument::removeGroup(const std::string_view name, std::string* error) {
    const auto found =
        std::find_if(groups_.begin(), groups_.end(),
                     [&](const EditorVariantGroup& group) { return group.name == name; });
    if (found == groups_.end()) {
        return setError(error, "variant group is not present: " + std::string(name));
    }
    groups_.erase(found);
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVariantDocument::addGroupMember(const std::string_view group, std::string member,
                                           std::string* error) {
    EditorVariantGroup* target = findGroup(group);
    if (target == nullptr) {
        return setError(error, "variant group is not present: " + std::string(group));
    }
    if (!validMember(member)) {
        return setError(error, "variant group member must be a project-relative path");
    }
    if (std::find(target->members.begin(), target->members.end(), member) !=
        target->members.end()) {
        return setError(error, "duplicate asset in variant group: " + member);
    }
    target->members.push_back(std::move(member));
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVariantDocument::removeGroupMember(const std::string_view group,
                                              const std::string_view member, std::string* error) {
    EditorVariantGroup* target = findGroup(group);
    if (target == nullptr) {
        return setError(error, "variant group is not present: " + std::string(group));
    }
    const auto found = std::find(target->members.begin(), target->members.end(), member);
    if (found == target->members.end()) {
        return setError(error,
                        "member is not present in the variant group: " + std::string(member));
    }
    target->members.erase(found);
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool EditorVariantDocument::moveGroupMember(const std::string_view group,
                                            const std::string_view member, const int delta,
                                            std::string* error) {
    EditorVariantGroup* target = findGroup(group);
    if (target == nullptr) {
        return setError(error, "variant group is not present: " + std::string(group));
    }
    const auto found = std::find(target->members.begin(), target->members.end(), member);
    if (found == target->members.end()) {
        return setError(error,
                        "member is not present in the variant group: " + std::string(member));
    }
    const auto index = static_cast<std::ptrdiff_t>(std::distance(target->members.begin(), found));
    const auto targetIndex = index + static_cast<std::ptrdiff_t>(delta);
    if (targetIndex < 0 || targetIndex >= static_cast<std::ptrdiff_t>(target->members.size()) ||
        delta == 0) {
        return setError(error, "variant group member cannot move to that position");
    }
    std::string value = std::move(*found);
    target->members.erase(found);
    target->members.insert(target->members.begin() + targetIndex, std::move(value));
    dirty_ = true;
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void EditorVariantDocument::applyTo(std::vector<std::string>& variants,
                                    std::map<std::string, std::vector<std::string>>& groups) const {
    variants = variants_;
    groups.clear();
    for (const EditorVariantGroup& group : groups_) {
        groups[group.name] = group.members;
    }
}

EditorVariantGroup* EditorVariantDocument::findGroup(const std::string_view name) noexcept {
    const auto found =
        std::find_if(groups_.begin(), groups_.end(),
                     [&](const EditorVariantGroup& group) { return group.name == name; });
    return found == groups_.end() ? nullptr : &*found;
}

const EditorVariantGroup*
EditorVariantDocument::findGroup(const std::string_view name) const noexcept {
    const auto found =
        std::find_if(groups_.begin(), groups_.end(),
                     [&](const EditorVariantGroup& group) { return group.name == name; });
    return found == groups_.end() ? nullptr : &*found;
}

} // namespace hbn::editor
