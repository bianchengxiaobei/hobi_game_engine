#include <hbn/script_csharp/script_file_watcher.hpp>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace hbn::script {
namespace {

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](const unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return value;
}

bool isWatchedExtension(const std::filesystem::path& path,
                        const std::vector<std::string>& extensions) {
    if (extensions.empty()) {
        return true;
    }
    const std::string extension = lower(path.extension().string());
    return std::any_of(
        extensions.begin(), extensions.end(),
        [&extension](const std::string& value) { return lower(value) == extension; });
}

bool isSkippedDirectory(const std::string& name) {
    return name == "bin" || name == "obj" || name == ".git" || name == ".vs";
}

using FileTimes = std::unordered_map<std::string, std::filesystem::file_time_type>;

std::string keyFor(const std::filesystem::path& path);

bool scan(const std::string& root, const std::vector<std::string>& extensions, FileTimes& files,
          std::string* error) {
    std::error_code filesystemError;
    if (!std::filesystem::is_directory(root, filesystemError) || filesystemError) {
        if (error != nullptr) {
            *error = "script watch root is not a directory: " + root;
        }
        return false;
    }

    std::filesystem::recursive_directory_iterator iterator(
        root, std::filesystem::directory_options::skip_permission_denied, filesystemError);
    const std::filesystem::recursive_directory_iterator end;
    while (iterator != end) {
        const std::filesystem::directory_entry entry = *iterator;
        filesystemError.clear();
        if (entry.is_directory(filesystemError)) {
            if (!filesystemError && isSkippedDirectory(entry.path().filename().string())) {
                iterator.disable_recursion_pending();
            }
            iterator.increment(filesystemError);
            if (filesystemError) {
                filesystemError.clear();
            }
            continue;
        }

        if (entry.is_regular_file(filesystemError) && !filesystemError &&
            isWatchedExtension(entry.path(), extensions)) {
            const auto modified = entry.last_write_time(filesystemError);
            if (!filesystemError) {
                files[keyFor(entry.path())] = modified;
            }
        }
        filesystemError.clear();
        iterator.increment(filesystemError);
        if (filesystemError) {
            filesystemError.clear();
        }
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::string keyFor(const std::filesystem::path& path) { return path.lexically_normal().string(); }

} // namespace

struct ScriptFileWatcher::Impl {
    std::string root;
    std::vector<std::string> extensions;
    FileTimes files;
    bool watching = false;
};

ScriptFileWatcher::ScriptFileWatcher() : impl_(std::make_unique<Impl>()) {}

ScriptFileWatcher::~ScriptFileWatcher() = default;

bool ScriptFileWatcher::watch(std::string root, const std::vector<std::string>& extensions,
                              std::string* error) {
    reset();
    if (root.empty()) {
        if (error != nullptr) {
            *error = "script watch root is required";
        }
        return false;
    }

    FileTimes files;
    if (!scan(root, extensions, files, error)) {
        return false;
    }
    impl_->root = std::move(root);
    impl_->extensions = extensions;
    impl_->files = std::move(files);
    impl_->watching = true;
    return true;
}

bool ScriptFileWatcher::poll() {
    if (!impl_->watching) {
        return false;
    }

    FileTimes current;
    if (!scan(impl_->root, impl_->extensions, current, nullptr)) {
        return false;
    }
    const bool changed = current != impl_->files;
    impl_->files = std::move(current);
    return changed;
}

void ScriptFileWatcher::reset() {
    impl_->root.clear();
    impl_->extensions.clear();
    impl_->files.clear();
    impl_->watching = false;
}

bool ScriptFileWatcher::watching() const noexcept { return impl_->watching; }

std::size_t ScriptFileWatcher::fileCount() const noexcept { return impl_->files.size(); }

} // namespace hbn::script
