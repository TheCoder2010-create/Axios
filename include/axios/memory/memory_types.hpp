#pragma once

#include "axios/hardware/hardware_info.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace axios::memory {

enum class MemoryPressureLevel {
    Normal,
    Elevated,
    High,
    Critical
};

[[nodiscard]] std::string pressure_level_to_string(MemoryPressureLevel level);

struct MemoryBudget {
    std::uint64_t physical_vram_bytes = 0;
    std::uint64_t available_vram_bytes = 0;
    std::uint64_t max_vram_bytes = 0;
    std::uint64_t vram_reserve_bytes = 0;
    std::uint64_t usable_vram_bytes = 0;

    std::uint64_t physical_ram_bytes = 0;
    std::uint64_t available_ram_bytes = 0;
    std::uint64_t max_ram_bytes = 0;
    std::uint64_t ram_reserve_bytes = 0;
    std::uint64_t usable_ram_bytes = 0;
};

struct ModelMemoryRequest {
    std::uint64_t file_size_bytes = 0;
    std::uint32_t layer_count = 32;
    std::uint32_t context_length = 4096;
    std::uint32_t embedding_size = 4096;
    std::int32_t requested_gpu_layers = -1;  // -1 = auto/max, 0 = CPU-only
    bool prefer_gpu = true;
};

struct ModelMemoryEstimate {
    std::uint64_t weights_bytes = 0;
    std::uint64_t kv_cache_bytes = 0;
    std::uint64_t compute_overhead_bytes = 0;
    std::uint64_t total_required_bytes = 0;

    std::uint64_t estimated_vram_bytes = 0;
    std::uint64_t estimated_ram_bytes = 0;
    std::int32_t recommended_gpu_layers = 0;
    std::uint32_t total_layers = 0;

    bool fits_fully_on_gpu = false;
    bool fits_in_budget = false;
    std::string placement_summary;
    std::vector<std::string> alternatives;
};

struct ModelAllocation {
    std::string model_id;
    std::string model_path;
    std::uint64_t vram_bytes = 0;
    std::uint64_t ram_bytes = 0;
    std::int32_t gpu_layers = 0;
    std::uint32_t context_length = 0;
    std::uint64_t last_used_ms = 0;
    bool active = false;
};

struct MemoryReport {
    MemoryBudget budget;
    MemoryPressureLevel vram_pressure = MemoryPressureLevel::Normal;
    MemoryPressureLevel ram_pressure = MemoryPressureLevel::Normal;
    std::uint64_t tracked_vram_bytes = 0;
    std::uint64_t tracked_ram_bytes = 0;
    std::vector<ModelAllocation> allocations;
};

}  // namespace axios::memory
