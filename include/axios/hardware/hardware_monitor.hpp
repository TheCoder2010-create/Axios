#pragma once

#include "axios/core/error.hpp"
#include "axios/hardware/hardware_info.hpp"

#include <filesystem>
#include <memory>

namespace axios::hardware {

class IGpuMonitor {
public:
    virtual ~IGpuMonitor() = default;
    [[nodiscard]] virtual GpuSubsystemInfo query() = 0;
};

class ISystemMonitor {
public:
    virtual ~ISystemMonitor() = default;
    [[nodiscard]] virtual std::string os_name() = 0;
    [[nodiscard]] virtual core::Result<CpuInfo> query_cpu() = 0;
    [[nodiscard]] virtual core::Result<SystemMemoryInfo> query_memory() = 0;
    [[nodiscard]] virtual core::Result<DiskInfo> query_disk(const std::filesystem::path& path) = 0;
};

class HardwareMonitor {
public:
    HardwareMonitor();
    HardwareMonitor(std::unique_ptr<ISystemMonitor> sys_monitor,
                    std::unique_ptr<IGpuMonitor> gpu_monitor);

    [[nodiscard]] core::Result<HardwareSnapshot> snapshot(
        const std::filesystem::path& disk_path = ".") const;
    [[nodiscard]] core::Result<CpuInfo> query_cpu() const;
    [[nodiscard]] core::Result<SystemMemoryInfo> query_memory() const;
    [[nodiscard]] GpuSubsystemInfo query_gpu() const;

    [[nodiscard]] static std::string format_summary(const HardwareSnapshot& snap);
    [[nodiscard]] static std::string format_gpu(const GpuSubsystemInfo& gpu);
    [[nodiscard]] static std::string format_memory(const HardwareSnapshot& snap);

private:
    std::unique_ptr<ISystemMonitor> sys_monitor_;
    std::unique_ptr<IGpuMonitor> gpu_monitor_;
};

[[nodiscard]] std::unique_ptr<ISystemMonitor> create_system_monitor();
[[nodiscard]] std::unique_ptr<IGpuMonitor> create_nvidia_gpu_monitor();

}  // namespace axios::hardware
