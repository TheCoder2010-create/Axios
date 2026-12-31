#include "axios/memory/memory_manager.hpp"

#include <algorithm>
#include <iomanip>
#include <limits>
#include <sstream>

namespace axios::memory {

namespace {

constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;
constexpr std::uint64_t kGiB = 1024ULL * 1024ULL * 1024ULL;

std::string format_mib(std::uint64_t bytes) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(0) << (static_cast<double>(bytes) / kMiB) << " MiB";
    return oss.str();
}

std::string format_gib(std::uint64_t bytes) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << (static_cast<double>(bytes) / kGiB) << " GiB";
    return oss.str();
}

MemoryPressureLevel classify_usage_pct(double used_pct) {
    if (used_pct >= 92.0) return MemoryPressureLevel::Critical;
    if (used_pct >= 82.0) return MemoryPressureLevel::High;
    if (used_pct >= 70.0) return MemoryPressureLevel::Elevated;
    return MemoryPressureLevel::Normal;
}

}  // namespace

std::string pressure_level_to_string(MemoryPressureLevel level) {
    switch (level) {
        case MemoryPressureLevel::Normal:
            return "normal";
        case MemoryPressureLevel::Elevated:
            return "elevated";
        case MemoryPressureLevel::High:
            return "high";
        case MemoryPressureLevel::Critical:
            return "critical";
    }
    return "unknown";
}

MemoryManager::MemoryManager(core::MemoryConfig config) : config_(std::move(config)) {}

void MemoryManager::update_config(const core::MemoryConfig& config) {
    std::lock_guard<std::mutex> lock(mutex_);
    config_ = config;
}

core::MemoryConfig MemoryManager::config() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_;
}

std::uint64_t MemoryManager::tracked_vram_locked() const {
    std::uint64_t total = 0;
    for (const auto& a : allocations_) {
        total += a.vram_bytes;
    }
    return total;
}

std::uint64_t MemoryManager::tracked_ram_locked() const {
    std::uint64_t total = 0;
    for (const auto& a : allocations_) {
        total += a.ram_bytes;
    }
    return total;
}

MemoryBudget MemoryManager::compute_budget(const hardware::HardwareSnapshot& hw) const {
    std::lock_guard<std::mutex> lock(mutex_);

    MemoryBudget b;
    b.max_vram_bytes = config_.max_vram_mb * kMiB;
    b.vram_reserve_bytes = config_.vram_reserve_mb * kMiB;
    b.max_ram_bytes = config_.max_ram_mb * kMiB;
    b.ram_reserve_bytes = config_.ram_reserve_mb * kMiB;

    if (hw.gpu.available && !hw.gpu.devices.empty()) {
        b.physical_vram_bytes = hw.gpu.devices[0].vram_total_bytes;
        b.available_vram_bytes = hw.gpu.devices[0].vram_free_bytes;

        const std::uint64_t hw_usable = b.available_vram_bytes > b.vram_reserve_bytes
                                            ? b.available_vram_bytes - b.vram_reserve_bytes
                                            : 0;
        const std::uint64_t tracked_vram = tracked_vram_locked();
        const std::uint64_t cfg_remaining = b.max_vram_bytes > tracked_vram
                                                ? b.max_vram_bytes - tracked_vram
                                                : 0;
        b.usable_vram_bytes = std::min(hw_usable, cfg_remaining);
    }

    b.physical_ram_bytes = hw.memory.total_bytes;
    b.available_ram_bytes = hw.memory.available_bytes;
    const std::uint64_t ram_hw_usable = b.available_ram_bytes > b.ram_reserve_bytes
                                            ? b.available_ram_bytes - b.ram_reserve_bytes
                                            : 0;
    const std::uint64_t tracked_ram = tracked_ram_locked();
    const std::uint64_t ram_cfg_remaining = b.max_ram_bytes > tracked_ram
                                                ? b.max_ram_bytes - tracked_ram
                                                : 0;
    b.usable_ram_bytes = std::min(ram_hw_usable, ram_cfg_remaining);

    return b;
}

ModelMemoryEstimate MemoryManager::estimate_model(const ModelMemoryRequest& request,
                                                  const hardware::HardwareSnapshot& hw) const {
    const MemoryBudget budget = compute_budget(hw);

    ModelMemoryEstimate est;
    est.total_layers = std::max<std::uint32_t>(1, request.layer_count);
    est.weights_bytes = request.file_size_bytes;

    // Conservative KV cache estimate assuming GQA (~1/4 embd) in FP16 for K and V
    const std::uint64_t kv_dim = std::max<std::uint64_t>(256, request.embedding_size / 4);
    est.kv_cache_bytes = 2ULL * est.total_layers * request.context_length * kv_dim * 2ULL;

    // Compute scratchpad / runtime buffers (clamped between 128 MiB and 512 MiB)
    est.compute_overhead_bytes = std::clamp<std::uint64_t>(
        est.weights_bytes / 10ULL, 128ULL * kMiB, 512ULL * kMiB);

    est.total_required_bytes = est.weights_bytes + est.kv_cache_bytes + est.compute_overhead_bytes;

    const bool gpu_usable = request.prefer_gpu && request.requested_gpu_layers != 0 &&
                            budget.usable_vram_bytes > est.compute_overhead_bytes;

    if (!gpu_usable) {
        est.recommended_gpu_layers = 0;
        est.estimated_vram_bytes = 0;
        est.estimated_ram_bytes = est.total_required_bytes;
        est.fits_fully_on_gpu = false;
        est.fits_in_budget = est.estimated_ram_bytes <= budget.usable_ram_bytes;

        std::ostringstream oss;
        oss << "CPU-only placement in System RAM (" << format_mib(est.estimated_ram_bytes) << ")";
        if (budget.usable_vram_bytes == 0) {
            oss << " — no usable GPU VRAM available";
        }
        est.placement_summary = oss.str();
    } else if (est.total_required_bytes <= budget.usable_vram_bytes &&
               (request.requested_gpu_layers < 0 ||
                static_cast<std::uint32_t>(request.requested_gpu_layers) >= est.total_layers)) {
        est.recommended_gpu_layers = static_cast<std::int32_t>(est.total_layers);
        est.estimated_vram_bytes = est.total_required_bytes;
        // Host-side staging/tokenizer buffer (separate from VRAM)
        est.estimated_ram_bytes = std::min<std::uint64_t>(256ULL * kMiB, est.weights_bytes / 8ULL + 64ULL * kMiB);
        est.fits_fully_on_gpu = true;
        est.fits_in_budget = est.estimated_ram_bytes <= budget.usable_ram_bytes;

        std::ostringstream oss;
        oss << "Full GPU placement (" << est.recommended_gpu_layers << "/" << est.total_layers
            << " layers in VRAM: " << format_mib(est.estimated_vram_bytes)
            << ", host staging RAM: " << format_mib(est.estimated_ram_bytes) << ")";
        est.placement_summary = oss.str();
    } else {
        // Partial CPU/GPU layer offloading
        const std::uint64_t per_layer_bytes =
            (est.weights_bytes + est.kv_cache_bytes) / est.total_layers;
        const std::uint64_t vram_for_layers = budget.usable_vram_bytes - est.compute_overhead_bytes;
        std::uint32_t max_fit_layers = per_layer_bytes > 0
                                           ? static_cast<std::uint32_t>(vram_for_layers / per_layer_bytes)
                                           : 0;
        if (request.requested_gpu_layers > 0) {
            max_fit_layers = std::min<std::uint32_t>(
                max_fit_layers, static_cast<std::uint32_t>(request.requested_gpu_layers));
        }
        max_fit_layers = std::min<std::uint32_t>(max_fit_layers, est.total_layers);

        est.recommended_gpu_layers = static_cast<std::int32_t>(max_fit_layers);
        est.estimated_vram_bytes = max_fit_layers > 0
                                       ? (max_fit_layers * per_layer_bytes + est.compute_overhead_bytes)
                                       : 0;
        const std::uint32_t cpu_layers = est.total_layers - max_fit_layers;
        est.estimated_ram_bytes = (cpu_layers * per_layer_bytes) +
                                  (max_fit_layers == 0 ? est.compute_overhead_bytes : 128ULL * kMiB);
        est.fits_fully_on_gpu = (max_fit_layers == est.total_layers);
        est.fits_in_budget = (est.estimated_vram_bytes <= budget.usable_vram_bytes) &&
                             (est.estimated_ram_bytes <= budget.usable_ram_bytes);

        std::ostringstream oss;
        oss << "Hybrid CPU/GPU split (" << max_fit_layers << "/" << est.total_layers
            << " layers in VRAM: " << format_mib(est.estimated_vram_bytes)
            << ", " << cpu_layers << " layers in System RAM: " << format_mib(est.estimated_ram_bytes)
            << "; expect PCIe host-device transfer overhead per token)";
        est.placement_summary = oss.str();
    }

    if (!est.fits_in_budget) {
        if (est.estimated_ram_bytes > budget.usable_ram_bytes) {
            est.alternatives.push_back(
                "System RAM budget exceeded (" + format_mib(est.estimated_ram_bytes) +
                " required vs " + format_mib(budget.usable_ram_bytes) +
                " usable). Close background applications or increase memory.max_ram_mb.");
        }
        if (est.estimated_vram_bytes > budget.usable_vram_bytes) {
            est.alternatives.push_back(
                "GPU VRAM budget exceeded. Reduce --gpu-layers to " +
                std::to_string(est.recommended_gpu_layers) + " or use --cpu-only.");
        }
        if (request.context_length > 2048) {
            est.alternatives.push_back(
                "Reduce context length (e.g., --ctx 2048) to shrink KV cache from " +
                format_mib(est.kv_cache_bytes) + ".");
        }
        est.alternatives.push_back(
            "Use a smaller quantization (e.g., Q4_K_M or Q3_K_M) or a smaller parameter model.");

        if (auto evict = suggest_eviction(est.estimated_vram_bytes, est.estimated_ram_bytes)) {
            est.alternatives.push_back("Unload inactive model '" + *evict + "' before loading.");
        }
    }

    return est;
}

core::Status MemoryManager::can_allocate(std::uint64_t vram_bytes,
                                         std::uint64_t ram_bytes,
                                         const hardware::HardwareSnapshot& hw) const {
    const MemoryBudget b = compute_budget(hw);
    if (vram_bytes > b.usable_vram_bytes) {
        return core::Error::make(
            core::ErrorCode::InsufficientMemory,
            "Requested VRAM (" + format_mib(vram_bytes) + ") exceeds usable VRAM budget (" +
                format_mib(b.usable_vram_bytes) + ")",
            "Reduce GPU layers or unload an active model");
    }
    if (ram_bytes > b.usable_ram_bytes) {
        return core::Error::make(
            core::ErrorCode::InsufficientMemory,
            "Requested System RAM (" + format_mib(ram_bytes) + ") exceeds usable RAM budget (" +
                format_mib(b.usable_ram_bytes) + ")",
            "Close background apps, use a smaller quantization, or reduce context length");
    }
    return core::Status::Ok();
}

core::Status MemoryManager::track_allocation(const ModelAllocation& allocation) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (allocation.model_id.empty()) {
        return core::Error::make(core::ErrorCode::InvalidArgument, "model_id must not be empty");
    }
    for (auto& existing : allocations_) {
        if (existing.model_id == allocation.model_id) {
            existing = allocation;
            return core::Status::Ok();
        }
    }
    allocations_.push_back(allocation);
    return core::Status::Ok();
}

bool MemoryManager::release_allocation(const std::string& model_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = std::remove_if(allocations_.begin(), allocations_.end(),
                                   [&](const ModelAllocation& a) { return a.model_id == model_id; });
    if (it == allocations_.end()) {
        return false;
    }
    allocations_.erase(it, allocations_.end());
    return true;
}

void MemoryManager::touch_allocation(const std::string& model_id,
                                     std::uint64_t timestamp_ms,
                                     bool active) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& a : allocations_) {
        if (a.model_id == model_id) {
            a.last_used_ms = timestamp_ms;
            a.active = active;
            break;
        }
    }
}

std::vector<ModelAllocation> MemoryManager::allocations() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return allocations_;
}

MemoryPressureLevel MemoryManager::detect_vram_pressure(const hardware::HardwareSnapshot& hw) {
    if (!hw.gpu.available || hw.gpu.devices.empty() || hw.gpu.devices[0].vram_total_bytes == 0) {
        return MemoryPressureLevel::Normal;
    }
    const auto& dev = hw.gpu.devices[0];
    const double used_pct = (static_cast<double>(dev.vram_used_bytes) * 100.0) /
                            static_cast<double>(dev.vram_total_bytes);
    return classify_usage_pct(used_pct);
}

MemoryPressureLevel MemoryManager::detect_ram_pressure(const hardware::HardwareSnapshot& hw) {
    return classify_usage_pct(hw.memory.used_percent);
}

std::optional<std::string> MemoryManager::suggest_eviction(std::uint64_t needed_vram_bytes,
                                                           std::uint64_t needed_ram_bytes) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (allocations_.empty()) {
        return std::nullopt;
    }

    const ModelAllocation* best_candidate = nullptr;
    std::uint64_t oldest_ts = (std::numeric_limits<std::uint64_t>::max)();

    for (const auto& a : allocations_) {
        if (a.active) {
            continue;
        }
        const bool helps_vram = (needed_vram_bytes > 0 && a.vram_bytes > 0);
        const bool helps_ram = (needed_ram_bytes > 0 && a.ram_bytes > 0);
        if (!helps_vram && !helps_ram) {
            continue;
        }
        if (a.last_used_ms < oldest_ts) {
            oldest_ts = a.last_used_ms;
            best_candidate = &a;
        }
    }

    if (best_candidate) {
        return best_candidate->model_id;
    }
    return std::nullopt;
}

MemoryReport MemoryManager::build_report(const hardware::HardwareSnapshot& hw) const {
    MemoryReport rep;
    rep.budget = compute_budget(hw);
    rep.vram_pressure = detect_vram_pressure(hw);
    rep.ram_pressure = detect_ram_pressure(hw);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        rep.allocations = allocations_;
        rep.tracked_vram_bytes = tracked_vram_locked();
        rep.tracked_ram_bytes = tracked_ram_locked();
    }
    return rep;
}

std::string MemoryManager::format_report(const MemoryReport& r) {
    std::ostringstream oss;
    oss << "AXIOS Memory Report\n"
        << "===================\n"
        << "GPU VRAM Budget:  " << format_mib(r.budget.usable_vram_bytes) << " usable / "
        << format_mib(r.budget.physical_vram_bytes) << " physical (pressure: "
        << pressure_level_to_string(r.vram_pressure) << ")\n"
        << "System RAM Budget:" << " " << format_mib(r.budget.usable_ram_bytes) << " usable / "
        << format_gib(r.budget.physical_ram_bytes) << " physical (pressure: "
        << pressure_level_to_string(r.ram_pressure) << ")\n"
        << "Tracked Models:   " << r.allocations.size()
        << " (VRAM: " << format_mib(r.tracked_vram_bytes)
        << ", RAM: " << format_mib(r.tracked_ram_bytes) << ")\n";

    for (const auto& a : r.allocations) {
        oss << "  - " << a.model_id << " [gpu_layers=" << a.gpu_layers
            << ", ctx=" << a.context_length
            << ", VRAM=" << format_mib(a.vram_bytes)
            << ", RAM=" << format_mib(a.ram_bytes)
            << ", " << (a.active ? "active" : "idle") << "]\n";
    }
    return oss.str();
}

std::string MemoryManager::format_estimate(const ModelMemoryEstimate& est) {
    std::ostringstream oss;
    oss << "Memory Estimate:\n"
        << "  Weights:    " << format_mib(est.weights_bytes) << "\n"
        << "  KV Cache:   " << format_mib(est.kv_cache_bytes) << "\n"
        << "  Overhead:   " << format_mib(est.compute_overhead_bytes) << "\n"
        << "  Placement:  " << est.placement_summary << "\n"
        << "  Fits:       " << (est.fits_in_budget ? "yes" : "NO") << "\n";
    if (!est.alternatives.empty()) {
        oss << "  Alternatives:\n";
        for (const auto& alt : est.alternatives) {
            oss << "    * " << alt << "\n";
        }
    }
    return oss.str();
}

}  // namespace axios::memory
