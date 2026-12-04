#pragma once

#include "cli.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace hobi::cli {

class AuditLog {
  public:
    bool open(const std::filesystem::path& path, std::string* error);
    bool write(std::string_view command, const std::vector<std::string>& argv,
               const Options& options, const Response& response, std::int64_t durationMs,
               std::string_view cwd, std::string* error);

  private:
    std::ofstream stream_;
};

} // namespace hobi::cli
