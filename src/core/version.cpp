#include "axios/core/version.hpp"
#include "axios/core/version_generated.hpp"

#include <sstream>

namespace axios::core {

std::string VersionInfo::format() const {
    std::ostringstream oss;
    oss << "AXIOS v" << version << " (" << platform << ", " << compiler << ", " << build_type
        << ", CUDA: " << (cuda_enabled ? "enabled" : "disabled") << ")";
    return oss.str();
}

VersionInfo get_version_info() {
    VersionInfo info{};
    info.major = AXIOS_VERSION_MAJOR;
    info.minor = AXIOS_VERSION_MINOR;
    info.patch = AXIOS_VERSION_PATCH;
    info.version = AXIOS_VERSION_STRING;

#ifdef NDEBUG
    info.build_type = "Release";
#else
    info.build_type = "Debug";
#endif

#if defined(_MSC_VER)
    info.compiler = "MSVC " + std::to_string(_MSC_VER);
#elif defined(__clang__)
    info.compiler = "Clang " + std::to_string(__clang_major__) + "." + std::to_string(__clang_minor__);
#elif defined(__GNUC__)
    info.compiler = "GCC " + std::to_string(__GNUC__) + "." + std::to_string(__GNUC_MINOR__);
#else
    info.compiler = "Unknown";
#endif

#if defined(_WIN32)
    info.platform = "Windows";
#elif defined(__APPLE__)
    info.platform = "macOS";
#elif defined(__linux__)
    info.platform = "Linux";
#else
    info.platform = "Unknown";
#endif

#ifdef AXIOS_CUDA_ENABLED
    info.cuda_enabled = true;
#else
    info.cuda_enabled = false;
#endif

    return info;
}

}  // namespace axios::core
