#include "axios/scheduler/scheduler.hpp"

#include <algorithm>
#include <sstream>

namespace axios::scheduler {

std::string schedule_action_to_string(ScheduleAction action) {
    switch (action) {
        case ScheduleAction::RunFullGpu:
            return "run_full_gpu";
        case ScheduleAction::RunHybridOffload:
            return "run_hybrid_offload";
        case ScheduleAction::RunCpuOnly:
            return "run_cpu_only";
        case ScheduleAction::EvictAndRun:
            return "evict_and_run";
        case ScheduleAction::Reject:
            return "reject";
    }
    return "unknown";
}

ResourceScheduler::ResourceScheduler(core::InferenceConfig inference_defaults,
                                     const memory::MemoryManager& memory_manager)
    : inference_defaults_(std::move(inference_defaults)),
      memory_manager_(memory_manager) {}

ScheduleDecision ResourceScheduler::schedule(const ScheduleRequest& request,
                                             const hardware::HardwareSnapshot& hw) const {
    ScheduleDecision dec;
    const auto budget = memory_manager_.compute_budget(hw);
    const auto vram_pressure = memory::MemoryManager::detect_vram_pressure(hw);
    const auto ram_pressure = memory::MemoryManager::detect_ram_pressure(hw);

    dec.recommended_context_length = request.memory_request.context_length;
    const std::uint32_t max_threads =
        std::max<std::uint32_t>(1, hw.cpu.logical_cores > 2 ? hw.cpu.logical_cores - 2 : 1);
    dec.recommended_threads = std::min(inference_defaults_.default_threads, max_threads);

    dec.explanation.push_back(
        "Hardware state: CPU=" + hw.cpu.model_name + " (" + std::to_string(hw.cpu.logical_cores) +
        " logical cores), RAM pressure=" + memory::pressure_level_to_string(ram_pressure) +
        ", VRAM pressure=" + memory::pressure_level_to_string(vram_pressure) + ".");

    if (request.priority == WorkloadPriority::Interactive) {
        dec.explanation.push_back(
            "Priority=Interactive: prioritizing GPU acceleration and low latency.");
    } else {
        dec.recommended_threads = std::max<std::uint32_t>(1, dec.recommended_threads / 2);
        dec.explanation.push_back(
            "Priority=Background: throttling CPU threads to " +
            std::to_string(dec.recommended_threads) + " to preserve system responsiveness.");
    }

    dec.memory_estimate = memory_manager_.estimate_model(request.memory_request, hw);
    dec.recommended_gpu_layers = dec.memory_estimate.recommended_gpu_layers;

    if (dec.memory_estimate.fits_in_budget) {
        if (dec.memory_estimate.fits_fully_on_gpu) {
            dec.action = ScheduleAction::RunFullGpu;
            dec.explanation.push_back(
                "Decision=RunFullGpu: entire model + KV cache fits within usable VRAM budget.");
        } else if (dec.recommended_gpu_layers > 0) {
            dec.action = ScheduleAction::RunHybridOffload;
            dec.explanation.push_back(
                "Decision=RunHybridOffload: VRAM cannot hold all layers; offloading " +
                std::to_string(dec.recommended_gpu_layers) + "/" +
                std::to_string(dec.memory_estimate.total_layers) +
                " layers to GPU and keeping remaining layers in System RAM.");
        } else {
            dec.action = ScheduleAction::RunCpuOnly;
            dec.explanation.push_back(
                "Decision=RunCpuOnly: running in System RAM (" +
                std::to_string(dec.recommended_threads) + " threads).");
        }
        return dec;
    }

    // Does not fit in current budget — check if evicting an inactive model would help
    if (auto evict = memory_manager_.suggest_eviction(
            dec.memory_estimate.estimated_vram_bytes,
            dec.memory_estimate.estimated_ram_bytes)) {
        dec.action = ScheduleAction::EvictAndRun;
        dec.evict_model_id = *evict;
        dec.explanation.push_back(
            "Decision=EvictAndRun: current budget exceeded, but unloading inactive model '" +
            *evict + "' frees resources for '" + request.model_id + "'.");
        return dec;
    }

    // Otherwise reject safely with alternatives
    dec.action = ScheduleAction::Reject;
    dec.alternatives = dec.memory_estimate.alternatives;
    dec.explanation.push_back(
        "Decision=Reject: unsafe resource overcommitment prevented (usable VRAM=" +
        std::to_string(budget.usable_vram_bytes / (1024ULL * 1024ULL)) + " MiB, usable RAM=" +
        std::to_string(budget.usable_ram_bytes / (1024ULL * 1024ULL)) + " MiB).");
    return dec;
}

std::string ResourceScheduler::format_decision(const ScheduleDecision& d) {
    std::ostringstream oss;
    oss << "AXIOS Scheduler Decision\n"
        << "========================\n"
        << "Action:      " << schedule_action_to_string(d.action) << "\n"
        << "GPU Layers:  " << d.recommended_gpu_layers << " / " << d.memory_estimate.total_layers << "\n"
        << "Context:     " << d.recommended_context_length << "\n"
        << "Threads:     " << d.recommended_threads << "\n";
    if (d.evict_model_id.has_value()) {
        oss << "Evict First: " << *d.evict_model_id << "\n";
    }
    oss << "Placement:   " << d.memory_estimate.placement_summary << "\n"
        << "Explanation:\n";
    for (const auto& line : d.explanation) {
        oss << "  - " << line << "\n";
    }
    if (!d.alternatives.empty()) {
        oss << "Alternatives:\n";
        for (const auto& alt : d.alternatives) {
            oss << "  * " << alt << "\n";
        }
    }
    return oss.str();
}

}  // namespace axios::scheduler
