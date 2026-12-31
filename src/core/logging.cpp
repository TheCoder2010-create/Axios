#include "axios/core/logging.hpp"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <vector>

#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

namespace axios::core {

namespace {

std::mutex g_log_mutex;
std::shared_ptr<spdlog::logger> g_logger;
std::filesystem::path g_log_file;

spdlog::level::level_enum to_spdlog_level(LogLevel level) {
    switch (level) {
        case LogLevel::Trace:
            return spdlog::level::trace;
        case LogLevel::Debug:
            return spdlog::level::debug;
        case LogLevel::Info:
            return spdlog::level::info;
        case LogLevel::Warn:
            return spdlog::level::warn;
        case LogLevel::Error:
            return spdlog::level::err;
        case LogLevel::Critical:
            return spdlog::level::critical;
        case LogLevel::Off:
            return spdlog::level::off;
    }
    return spdlog::level::info;
}

}  // namespace

Result<LogLevel> parse_log_level(const std::string& level_str) {
    std::string lower = level_str;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (lower == "trace") return LogLevel::Trace;
    if (lower == "debug") return LogLevel::Debug;
    if (lower == "info") return LogLevel::Info;
    if (lower == "warn" || lower == "warning") return LogLevel::Warn;
    if (lower == "error") return LogLevel::Error;
    if (lower == "critical") return LogLevel::Critical;
    if (lower == "off") return LogLevel::Off;

    return Error::make(ErrorCode::InvalidArgument,
                       "Unknown log level: '" + level_str + "'",
                       "Expected one of: trace, debug, info, warn, error, critical, off");
}

std::string log_level_to_string(LogLevel level) {
    switch (level) {
        case LogLevel::Trace:
            return "trace";
        case LogLevel::Debug:
            return "debug";
        case LogLevel::Info:
            return "info";
        case LogLevel::Warn:
            return "warn";
        case LogLevel::Error:
            return "error";
        case LogLevel::Critical:
            return "critical";
        case LogLevel::Off:
            return "off";
    }
    return "info";
}

Status Logging::init(const std::filesystem::path& log_dir,
                     LogLevel level,
                     bool console_output) {
    std::lock_guard<std::mutex> lock(g_log_mutex);

    try {
        std::error_code ec;
        std::filesystem::create_directories(log_dir, ec);
        if (ec) {
            return Error::make(ErrorCode::IoError,
                               "Failed to create log directory: " + log_dir.string(),
                               ec.message());
        }

        const auto log_path = log_dir / "axios.log";
        std::vector<spdlog::sink_ptr> sinks;

        // 5 MB per file, 3 rotated backups
        auto file_sink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
            log_path.string(), 5 * 1024 * 1024, 3);
        file_sink->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] [tid %t] %v");
        sinks.push_back(file_sink);

        if (console_output) {
            auto console_sink = std::make_shared<spdlog::sinks::stderr_color_sink_mt>();
            console_sink->set_pattern("[%H:%M:%S] [%^%l%$] %v");
            sinks.push_back(console_sink);
        }

        if (g_logger) {
            spdlog::drop("axios");
            g_logger.reset();
        }

        g_logger = std::make_shared<spdlog::logger>("axios", sinks.begin(), sinks.end());
        g_logger->set_level(to_spdlog_level(level));
        g_logger->flush_on(spdlog::level::warn);
        spdlog::register_logger(g_logger);

        g_log_file = log_path;
        return Status::Ok();
    } catch (const std::exception& ex) {
        return Error::make(ErrorCode::InternalError,
                           "Failed to initialize logger",
                           ex.what());
    }
}

void Logging::shutdown() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_logger) {
        g_logger->flush();
        spdlog::drop("axios");
        g_logger.reset();
    }
}

void Logging::set_level(LogLevel level) {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    if (g_logger) {
        g_logger->set_level(to_spdlog_level(level));
    }
}

bool Logging::is_initialized() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    return g_logger != nullptr;
}

std::shared_ptr<spdlog::logger> Logging::logger() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    return g_logger;
}

std::filesystem::path Logging::log_file_path() {
    std::lock_guard<std::mutex> lock(g_log_mutex);
    return g_log_file;
}

}  // namespace axios::core
