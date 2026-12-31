#pragma once

#include "axios/core/config.hpp"
#include "axios/hardware/hardware_info.hpp"
#include "axios/memory/memory_manager.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace axios::scheduler {

enum class WorkloadPriority {
    Interactive,
    Background
};

enum class ScheduleAction {
    RunFullGpu,
    RunHybridOffload,
    RunCpuOnly,
    EvictAndRun,
    Reject
};

[[nodiscard]] std::string schedule_action_to_string(ScheduleAction action);

struct ScheduleRequest {
    std::string model_id;
    memory::ModelMemoryRequest memory_request;
    WorkloadPriority priority = WorkloadPriority::Interactive;
};

struct ScheduleDecision {
    ScheduleAction action = ScheduleAction::Reject;
    std::int32_t recommended_gpu_layers = 0;
    std::uint32_t recommended_context_length = 4096;
    std::uint32_t recommended_threads = 6;
    std::optional<std::string> evict_model_id;
    memory::ModelMemoryEstimate memory_estimate;
    std::vector<std::string> explanation;
    std::vector<std::string> alternatives;
};

class ResourceScheduler {
public:
    ResourceScheduler(core::InferenceConfig inference_defaults,
                      const memory::MemoryManager& memory_manager);

    [[nodiscard]] ScheduleDecision schedule(
        const ScheduleRequest& request,
        const hardware::HardwareSnapshot& hw) const;

    [[nodiscard]] static std::string format_decision(const ScheduleDecision& decision);

private:
    core::InferenceConfig inference_defaults_;
    const memory::MemoryManager& memory_manager_;
};

}  // namespace axios::scheduler
