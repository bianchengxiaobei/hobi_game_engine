#pragma once

#include <string>

#include <hbn/core/result.hpp>

namespace hbn::platform {

struct ProcessDesc {
    std::string commandLine;
    std::string workingDirectory;
};

class IProcess {
  public:
    virtual ~IProcess() = default;

    virtual Result<int> run(const ProcessDesc& desc) const = 0;
};

} // namespace hbn::platform
