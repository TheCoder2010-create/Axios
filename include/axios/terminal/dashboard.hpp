#pragma once

#include "axios/core/runtime_api.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace axios::terminal {

struct DashboardState {
    std::string version_banner;
    core::AxiosConfig config;
    hardware::HardwareSnapshot hardware;
    memory::MemoryReport memory_report;
    std::vector<models::ModelEntry> models;
    std::optional<std::string> active_model_id;
    inference::ExecutionStatus inference_status = inference::ExecutionStatus::Idle;
    std::vector<storage::MemoryRecord> memories;
    std::vector<std::string> logs;
    bool has_hardware = false;
};

class Dashboard {
public:
    explicit Dashboard(core::IRuntimeService& runtime);

    [[nodiscard]] DashboardState collect_state() const;
    [[nodiscard]] int run();

private:
    core::IRuntimeService& runtime_;
};

}  // namespace axios::terminal
