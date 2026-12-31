#include "axios/hardware/hardware_monitor.hpp"

#include <iomanip>
#include <sstream>

namespace axios::hardware {

namespace {

std::string format_mib(std::uint64_t bytes) {
    const double mib = static_cast<double>(bytes) / (1024.0 * 1024.0);
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(0) << mib << " MiB";
    return oss.str();
}

std::string format_gib(std::uint64_t bytes) {
    const double gib = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << gib << " GiB";
    return oss.str();
}

}  // namespace

HardwareMonitor::HardwareMonitor()
    : sys_monitor_(create_system_monitor()),
      gpu_monitor_(create_nvidia_gpu_monitor()) {}

HardwareMonitor::HardwareMonitor(std::unique_ptr<ISystemMonitor> sys_monitor,
                                 std::unique_ptr<IGpuMonitor> gpu_monitor)
    : sys_monitor_(std::move(sys_monitor)),
      gpu_monitor_(std::move(gpu_monitor)) {}

core::Result<HardwareSnapshot> HardwareMonitor::snapshot(const std::filesystem::path& disk_path) const {
    if (!sys_monitor_) {
        return core::Error::make(core::ErrorCode::HardwareUnavailable,
                                 "System hardware monitor is unavailable on this platform");
    }

    HardwareSnapshot snap;
    snap.os_name = sys_monitor_->os_name();

    auto cpu_res = sys_monitor_->query_cpu();
    if (!cpu_res) {
        return cpu_res.error();
    }
    snap.cpu = cpu_res.value();

    auto mem_res = sys_monitor_->query_memory();
    if (!mem_res) {
        return mem_res.error();
    }
    snap.memory = mem_res.value();

    auto disk_res = sys_monitor_->query_disk(disk_path);
    if (disk_res) {
        snap.workspace_disk = disk_res.value();
    }

    if (gpu_monitor_) {
        snap.gpu = gpu_monitor_->query();
    } else {
        snap.gpu.available = false;
        snap.gpu.backend_name = "none";
        snap.gpu.unavailable_reason = "No GPU monitor configured";
    }

    return snap;
}

core::Result<CpuInfo> HardwareMonitor::query_cpu() const {
    if (!sys_monitor_) {
        return core::Error::make(core::ErrorCode::HardwareUnavailable,
                                 "System hardware monitor is unavailable");
    }
    return sys_monitor_->query_cpu();
}

core::Result<SystemMemoryInfo> HardwareMonitor::query_memory() const {
    if (!sys_monitor_) {
        return core::Error::make(core::ErrorCode::HardwareUnavailable,
                                 "System hardware monitor is unavailable");
    }
    return sys_monitor_->query_memory();
}

GpuSubsystemInfo HardwareMonitor::query_gpu() const {
    if (!gpu_monitor_) {
        GpuSubsystemInfo info;
        info.available = false;
        info.backend_name = "none";
        info.unavailable_reason = "No GPU monitor configured";
        return info;
    }
    return gpu_monitor_->query();
}

std::string HardwareMonitor::format_summary(const HardwareSnapshot& snap) {
    std::ostringstream oss;
    oss << "AXIOS Hardware Report\n"
        << "=====================\n"
        << "OS:           " << snap.os_name << "\n"
        << "CPU:          " << snap.cpu.model_name
        << " (" << snap.cpu.logical_cores << " logical cores, " << snap.cpu.architecture << ")\n";
    if (snap.cpu.utilization_percent.has_value()) {
        oss << "CPU Usage:    " << std::fixed << std::setprecision(1)
            << *snap.cpu.utilization_percent << "%\n";
    }
    oss << "\n" << format_memory(snap) << "\n" << format_gpu(snap.gpu);
    return oss.str();
}

std::string HardwareMonitor::format_memory(const HardwareSnapshot& snap) {
    std::ostringstream oss;
    oss << "System Memory\n"
        << "-------------\n"
        << "Total RAM:     " << format_mib(snap.memory.total_bytes)
        << " (" << format_gib(snap.memory.total_bytes) << ")\n"
        << "Available RAM: " << format_mib(snap.memory.available_bytes)
        << " (" << format_gib(snap.memory.available_bytes) << ")\n"
        << "Used RAM:      " << format_mib(snap.memory.used_bytes)
        << " (" << std::fixed << std::setprecision(1) << snap.memory.used_percent << "%)\n";

    if (snap.workspace_disk.has_value()) {
        oss << "Disk Free:     " << format_gib(snap.workspace_disk->available_bytes)
            << " / " << format_gib(snap.workspace_disk->total_bytes)
            << " (" << snap.workspace_disk->path << ")\n";
    }
    return oss.str();
}

std::string HardwareMonitor::format_gpu(const GpuSubsystemInfo& gpu) {
    std::ostringstream oss;
    oss << "GPU Subsystem (" << gpu.backend_name << ")\n"
        << "---------------------\n";
    if (!gpu.available) {
        oss << "Status:       Unavailable";
        if (!gpu.unavailable_reason.empty()) {
            oss << " (" << gpu.unavailable_reason << ")";
        }
        oss << "\n";
        return oss.str();
    }

    if (!gpu.driver_version.empty()) {
        oss << "Driver:       " << gpu.driver_version << "\n";
    }
    if (gpu.cuda_driver_version_major.has_value() && gpu.cuda_driver_version_minor.has_value()) {
        oss << "CUDA Driver:  " << *gpu.cuda_driver_version_major << "."
            << *gpu.cuda_driver_version_minor << "\n";
    }

    for (const auto& dev : gpu.devices) {
        oss << "GPU [" << dev.index << "]:      " << dev.name << "\n";
        if (!dev.architecture.empty()) {
            oss << "  Arch / SM:  " << dev.architecture;
            if (dev.cuda_compute_major.has_value() && dev.cuda_compute_minor.has_value()) {
                oss << " (sm_" << *dev.cuda_compute_major << *dev.cuda_compute_minor << ")";
            }
            oss << "\n";
        }
        oss << "  VRAM Total: " << format_mib(dev.vram_total_bytes)
            << " (" << format_gib(dev.vram_total_bytes) << ")\n"
            << "  VRAM Free:  " << format_mib(dev.vram_free_bytes)
            << " | Used: " << format_mib(dev.vram_used_bytes) << "\n";
        if (dev.gpu_utilization_percent.has_value()) {
            oss << "  GPU Util:   " << *dev.gpu_utilization_percent << "%";
            if (dev.memory_utilization_percent.has_value()) {
                oss << " | Mem Ctrl Util: " << *dev.memory_utilization_percent << "%";
            }
            oss << "\n";
        }
        if (dev.temperature_celsius.has_value()) {
            oss << "  Temp:       " << *dev.temperature_celsius << " C\n";
        }
        if (dev.power_usage_watts.has_value()) {
            oss << "  Power:      " << std::fixed << std::setprecision(1) << *dev.power_usage_watts << " W";
            if (dev.power_limit_watts.has_value()) {
                oss << " / " << std::fixed << std::setprecision(1) << *dev.power_limit_watts << " W";
            }
            oss << "\n";
        }
    }
    return oss.str();
}

}  // namespace axios::hardware
