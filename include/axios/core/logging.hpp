#pragma once

#include "axios/core/error.hpp"

#include <filesystem>
#include <memory>
#include <string>

#include <spdlog/spdlog.h>

namespace axios::core {

enum class LogLevel {
    Trace,
    Debug,
    Info,
    Warn,
    Error,
    Critical,
    Off
};

[[nodiscard]] Result<LogLevel> parse_log_level(const std::string& level_str);
[[nodiscard]] std::string log_level_to_string(LogLevel level);

class Logging {
public:
    static Status init(const std::filesystem::path& log_dir,
                       LogLevel level = LogLevel::Info,
                       bool console_output = false);
    static void shutdown();
    static void set_level(LogLevel level);
    [[nodiscard]] static bool is_initialized();
    [[nodiscard]] static std::shared_ptr<spdlog::logger> logger();
    [[nodiscard]] static std::filesystem::path log_file_path();
};

}  // namespace axios::core

#define AXIOS_LOG_TRACE(...)    do { if (auto l = ::axios::core::Logging::logger()) l->trace(__VA_ARGS__); } while (0)
#define AXIOS_LOG_DEBUG(...)    do { if (auto l = ::axios::core::Logging::logger()) l->debug(__VA_ARGS__); } while (0)
#define AXIOS_LOG_INFO(...)     do { if (auto l = ::axios::core::Logging::logger()) l->info(__VA_ARGS__); } while (0)
#define AXIOS_LOG_WARN(...)     do { if (auto l = ::axios::core::Logging::logger()) l->warn(__VA_ARGS__); } while (0)
#define AXIOS_LOG_ERROR(...)    do { if (auto l = ::axios::core::Logging::logger()) l->error(__VA_ARGS__); } while (0)
#define AXIOS_LOG_CRITICAL(...) do { if (auto l = ::axios::core::Logging::logger()) l->critical(__VA_ARGS__); } while (0)
