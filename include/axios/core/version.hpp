#pragma once

#include <string>

namespace axios::core {

struct VersionInfo {
    int major;
    int minor;
    int patch;
    std::string version;
    std::string build_type;
    std::string compiler;
    std::string platform;
    bool cuda_enabled;

    [[nodiscard]] std::string format() const;
};

[[nodiscard]] VersionInfo get_version_info();

}  // namespace axios::core
