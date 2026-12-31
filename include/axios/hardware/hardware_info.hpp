#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace axios::hardware {

struct CpuInfo {
    std::string model_name;
    std::string architecture;
    std::uint32_t logical_cores = 0;
    std::optional<double> utilization_percent;
};

struct SystemMemoryInfo {
    std::uint64_t total_bytes = 0;
    std::uint64_t available_bytes = 0;
    std::uint64_t used_bytes = 0;
    double used_percent = 0.0;
};

struct DiskInfo {
    std::string path;
    std::uint64_t total_bytes = 0;
    std::uint64_t available_bytes = 0;
};

struct GpuDeviceInfo {
    std::uint32_t index = 0;
    std::string name;
    std::string uuid;
    std::string architecture;
    std::optional<int> cuda_compute_major;
    std::optional<int> cuda_compute_minor;
    std::uint64_t vram_total_bytes = 0;
    std::uint64_t vram_used_bytes = 0;
    std::uint64_t vram_free_bytes = 0;
    std::optional<std::uint32_t> gpu_utilization_percent;
    std::optional<std::uint32_t> memory_utilization_percent;
    std::optional<std::uint32_t> temperature_celsius;
    std::optional<double> power_usage_watts;
    std::optional<double> power_limit_watts;
};

struct GpuSubsystemInfo {
    bool available = false;
    std::string backend_name;
    std::string driver_version;
    std::optional<int> cuda_driver_version_major;
    std::optional<int> cuda_driver_version_minor;
    std::string unavailable_reason;
    std::vector<GpuDeviceInfo> devices;
};

struct HardwareSnapshot {
    std::string os_name;
    CpuInfo cpu;
    SystemMemoryInfo memory;
    std::optional<DiskInfo> workspace_disk;
    GpuSubsystemInfo gpu;
};

}  // namespace axios::hardware
