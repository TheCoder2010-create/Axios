#pragma once

#include "axios/core/config.hpp"
#include "axios/hardware/hardware_monitor.hpp"
#include "axios/memory/memory_manager.hpp"
#include "axios/models/model_types.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace axios::terminal {

struct DashboardState {
    std::string version_banner;
    hardware::HardwareSnapshot hardware;
    memory::MemoryReport memory_report;
    std::vector<models::ModelEntry> models;
    std::size_t stored_memories_count = 0;
    bool has_hardware = false;
};

class Dashboard {
public:
    explicit Dashboard(core::AxiosConfig config);

    [[nodiscard]] DashboardState collect_state() const;
    [[nodiscard]] int run();

private:
    core::AxiosConfig config_;
};

}  // namespace axios::terminal
