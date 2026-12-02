#include "script_compiler_backend.hpp"

namespace hbn::script::detail {

bool runScriptBuild(const ScriptBuildRequest&, ScriptBuildProcessResult&, std::string* error) {
    if (error != nullptr) {
        *error = "script compilation is only available on Windows";
    }
    return false;
}

} // namespace hbn::script::detail
