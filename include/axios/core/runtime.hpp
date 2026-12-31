#pragma once

#include "axios/core/config.hpp"
#include "axios/core/error.hpp"

#include <atomic>
#include <mutex>

namespace axios::core {

enum class RuntimeState {
    Uninitialized,
    Running,
    Stopped
};

class Runtime {
public:
    Runtime() = default;
    ~Runtime();

    Runtime(const Runtime&) = delete;
    Runtime& operator=(const Runtime&) = delete;
    Runtime(Runtime&&) = delete;
    Runtime& operator=(Runtime&&) = delete;

    [[nodiscard]] Status initialize(const AxiosConfig& config, bool console_logs = false);
    void shutdown();

    [[nodiscard]] RuntimeState state() const noexcept;
    [[nodiscard]] bool is_running() const noexcept;
    [[nodiscard]] const AxiosConfig& config() const noexcept;

private:
    mutable std::mutex mutex_;
    AxiosConfig config_;
    std::atomic<RuntimeState> state_{RuntimeState::Uninitialized};
};

}  // namespace axios::core
