#pragma once

#include "axios/core/config.hpp"
#include "axios/core/error.hpp"
#include "axios/hardware/hardware_monitor.hpp"
#include "axios/memory/memory_types.hpp"

#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace axios::memory {

class MemoryManager {
public:
    explicit MemoryManager(core::MemoryConfig config);

    void update_config(const core::MemoryConfig& config);
    [[nodiscard]] core::MemoryConfig config() const;

    [[nodiscard]] MemoryBudget compute_budget(const hardware::HardwareSnapshot& hw) const;

    [[nodiscard]] ModelMemoryEstimate estimate_model(
        const ModelMemoryRequest& request,
        const hardware::HardwareSnapshot& hw) const;

    [[nodiscard]] core::Status can_allocate(
        std::uint64_t vram_bytes,
        std::uint64_t ram_bytes,
        const hardware::HardwareSnapshot& hw) const;

    [[nodiscard]] core::Status track_allocation(const ModelAllocation& allocation);
    [[nodiscard]] bool release_allocation(const std::string& model_id);
    void touch_allocation(const std::string& model_id, std::uint64_t timestamp_ms, bool active);
    [[nodiscard]] std::vector<ModelAllocation> allocations() const;

    [[nodiscard]] static MemoryPressureLevel detect_vram_pressure(
        const hardware::HardwareSnapshot& hw);
    [[nodiscard]] static MemoryPressureLevel detect_ram_pressure(
        const hardware::HardwareSnapshot& hw);

    [[nodiscard]] std::optional<std::string> suggest_eviction(
        std::uint64_t needed_vram_bytes,
        std::uint64_t needed_ram_bytes) const;

    [[nodiscard]] MemoryReport build_report(const hardware::HardwareSnapshot& hw) const;
    [[nodiscard]] static std::string format_report(const MemoryReport& report);
    [[nodiscard]] static std::string format_estimate(const ModelMemoryEstimate& estimate);

private:
    std::uint64_t tracked_vram_locked() const;
    std::uint64_t tracked_ram_locked() const;

    mutable std::mutex mutex_;
    core::MemoryConfig config_;
    std::vector<ModelAllocation> allocations_;
};

}  // namespace axios::memory
