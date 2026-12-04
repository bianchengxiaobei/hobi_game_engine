#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace hbn::editor {

struct EditorVariantGroup {
    std::string name;
    std::vector<std::string> members;
};

// Project-level variant draft. The implicit default variant is always
// available even when `variants()` is empty. Changes are not applied to the
// import database until the caller saves the project and reimports.
class EditorVariantDocument {
  public:
    void reset(std::vector<std::string> variants,
               const std::map<std::string, std::vector<std::string>>& groups);

    [[nodiscard]] const std::vector<std::string>& variants() const noexcept { return variants_; }
    [[nodiscard]] const std::vector<EditorVariantGroup>& groups() const noexcept { return groups_; }
    [[nodiscard]] bool dirty() const noexcept { return dirty_; }
    void markSaved() noexcept { dirty_ = false; }

    bool addVariant(std::string name, std::string* error = nullptr);
    bool removeVariant(std::string_view name, std::string* error = nullptr);
    bool copyVariant(std::string_view source, std::string name, std::string* error = nullptr);

    bool addGroup(std::string name, std::string* error = nullptr);
    bool removeGroup(std::string_view name, std::string* error = nullptr);
    bool addGroupMember(std::string_view group, std::string member, std::string* error = nullptr);
    bool removeGroupMember(std::string_view group, std::string_view member,
                           std::string* error = nullptr);
    bool moveGroupMember(std::string_view group, std::string_view member, int delta,
                         std::string* error = nullptr);

    void applyTo(std::vector<std::string>& variants,
                 std::map<std::string, std::vector<std::string>>& groups) const;

  private:
    EditorVariantGroup* findGroup(std::string_view name) noexcept;
    const EditorVariantGroup* findGroup(std::string_view name) const noexcept;

    std::vector<std::string> variants_;
    std::vector<EditorVariantGroup> groups_;
    bool dirty_ = false;
};

} // namespace hbn::editor
