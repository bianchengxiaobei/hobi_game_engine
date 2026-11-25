#include <hbn/platform/file_system.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <utility>

namespace hbn::platform {

namespace {

std::filesystem::path toPath(std::string_view path) {
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
}

std::string fromPath(const std::filesystem::path& path) {
    const std::u8string value = path.u8string();
    return std::string(reinterpret_cast<const char*>(value.data()), value.size());
}

class FileSystem final : public IFileSystem {
  public:
    bool exists(std::string_view path) const override {
        std::error_code error;
        return std::filesystem::exists(toPath(path), error);
    }

    Result<std::vector<std::byte>> readFile(std::string_view path) const override {
        std::ifstream input(toPath(path), std::ios::binary | std::ios::ate);
        if (!input) {
            return Result<std::vector<std::byte>>::failure("failed to open file: " +
                                                           std::string(path));
        }

        const std::streamoff end = input.tellg();
        if (end < 0) {
            return Result<std::vector<std::byte>>::failure("failed to size file: " +
                                                           std::string(path));
        }

        std::vector<std::byte> data(static_cast<std::size_t>(end));
        if (!data.empty()) {
            input.seekg(0, std::ios::beg);
            input.read(reinterpret_cast<char*>(data.data()),
                       static_cast<std::streamsize>(data.size()));
            if (!input) {
                return Result<std::vector<std::byte>>::failure("failed to read file: " +
                                                               std::string(path));
            }
        }
        return Result<std::vector<std::byte>>::success(std::move(data));
    }

    Result<void> writeFile(std::string_view path, ByteSpan data) override {
        std::ofstream output(toPath(path), std::ios::binary | std::ios::trunc);
        if (!output) {
            return Result<void>::failure("failed to open file for writing: " + std::string(path));
        }

        if (!data.empty()) {
            output.write(reinterpret_cast<const char*>(data.data()),
                         static_cast<std::streamsize>(data.size()));
            if (!output) {
                return Result<void>::failure("failed to write file: " + std::string(path));
            }
        }
        return Result<void>::success();
    }

    Result<void> replaceFile(std::string_view source, std::string_view destination) override {
        std::error_code error;
        std::filesystem::rename(toPath(source), toPath(destination), error);
        if (error) {
            return Result<void>::failure("failed to replace file " + std::string(destination) +
                                         ": " + error.message());
        }
        return Result<void>::success();
    }

    Result<void> removeFile(std::string_view path) override {
        std::error_code error;
        std::filesystem::remove(toPath(path), error);
        if (error) {
            return Result<void>::failure("failed to remove file " + std::string(path) + ": " +
                                         error.message());
        }
        return Result<void>::success();
    }

    Result<void> createDirectories(std::string_view path) override {
        std::error_code error;
        std::filesystem::create_directories(toPath(path), error);
        if (error) {
            return Result<void>::failure("failed to create directories: " + std::string(path));
        }
        return Result<void>::success();
    }

    Result<std::vector<FileEntry>> list(std::string_view directory) const override {
        std::error_code error;
        std::filesystem::directory_iterator iterator(toPath(directory), error);
        if (error) {
            return Result<std::vector<FileEntry>>::failure("failed to open directory: " +
                                                           std::string(directory));
        }

        std::vector<FileEntry> entries;
        const std::filesystem::directory_iterator end;
        while (iterator != end) {
            const std::filesystem::directory_entry& entry = *iterator;
            FileEntry file;
            file.name = fromPath(entry.path().filename());
            file.directory = entry.is_directory(error);
            if (!file.directory) {
                const std::uintmax_t size = entry.file_size(error);
                if (!error) {
                    file.size = static_cast<std::uint64_t>(size);
                }
            }
            error.clear();
            entries.push_back(std::move(file));
            iterator.increment(error);
            if (error) {
                return Result<std::vector<FileEntry>>::failure("failed to enumerate directory: " +
                                                               std::string(directory));
            }
        }
        return Result<std::vector<FileEntry>>::success(std::move(entries));
    }
};

} // namespace

std::unique_ptr<IFileSystem> createFileSystem() { return std::make_unique<FileSystem>(); }

} // namespace hbn::platform
