#include "axios/core/runtime.hpp"
#include "axios/core/logging.hpp"
#include "axios/core/version.hpp"

#include <filesystem>

namespace axios::core {

Runtime::~Runtime() {
    shutdown();
}

Status Runtime::initialize(const AxiosConfig& config, bool console_logs) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (state_.load() == RuntimeState::Running) {
        return Error::make(ErrorCode::AlreadyExists, "AXIOS runtime is already running");
    }

    if (auto valid = ConfigLoader::validate(config); !valid) {
        return valid;
    }

    std::error_code ec;
    for (const auto& dir : {config.runtime.log_dir, config.runtime.data_dir, config.runtime.models_dir}) {
        std::filesystem::create_directories(dir, ec);
        if (ec) {
            return Error::make(ErrorCode::IoError,
                               "Failed to create runtime directory: " + dir,
                               ec.message());
        }
    }

    auto log_level = parse_log_level(config.runtime.log_level);
    if (!log_level) {
        return log_level.error();
    }

    if (auto log_status = Logging::init(config.runtime.log_dir, log_level.value(), console_logs);
        !log_status) {
        return log_status;
    }

    config_ = config;
    state_.store(RuntimeState::Running);

    AXIOS_LOG_INFO("Initialized {}", get_version_info().format());
    if (!config_.loaded_from.empty()) {
        AXIOS_LOG_INFO("Loaded configuration from {}", config_.loaded_from.string());
    } else {
        AXIOS_LOG_INFO("Using default configuration");
    }

    return Status::Ok();
}

void Runtime::shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_.load() == RuntimeState::Running) {
        AXIOS_LOG_INFO("Shutting down AXIOS runtime");
        Logging::shutdown();
        state_.store(RuntimeState::Stopped);
    }
}

RuntimeState Runtime::state() const noexcept {
    return state_.load();
}

bool Runtime::is_running() const noexcept {
    return state_.load() == RuntimeState::Running;
}

const AxiosConfig& Runtime::config() const noexcept {
    return config_;
}

}  // namespace axios::core
