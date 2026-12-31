#include "axios/hardware/hardware_monitor.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#ifdef _MSC_VER
#include <intrin.h>
#endif
#elif defined(__linux__)
#include <sys/utsname.h>
#include <unistd.h>
#endif

namespace axios::hardware {

namespace {

std::string trim(std::string s) {
    auto not_space = [](unsigned char ch) { return !std::isspace(ch); };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
    return s;
}

#ifdef _WIN32

std::uint64_t filetime_to_u64(const FILETIME& ft) {
    return (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) |
           static_cast<std::uint64_t>(ft.dwLowDateTime);
}

std::string query_x86_brand_string() {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
    int cpu_info[4] = {0, 0, 0, 0};
    __cpuid(cpu_info, static_cast<int>(0x80000000));
    const unsigned int max_ext = static_cast<unsigned int>(cpu_info[0]);
    if (max_ext < 0x80000004) {
        return {};
    }

    std::array<char, 49> brand{};
    for (unsigned int i = 0; i < 3; ++i) {
        __cpuid(cpu_info, static_cast<int>(0x80000002 + i));
        std::memcpy(brand.data() + i * 16, cpu_info, sizeof(cpu_info));
    }
    brand[48] = '\0';
    return trim(std::string(brand.data()));
#else
    return {};
#endif
}

class WindowsSystemMonitor final : public ISystemMonitor {
public:
    std::string os_name() override {
        SYSTEM_INFO si{};
        GetNativeSystemInfo(&si);
        return "Windows (x64)";
    }

    core::Result<CpuInfo> query_cpu() override {
        SYSTEM_INFO si{};
        GetNativeSystemInfo(&si);

        CpuInfo info;
        info.logical_cores = static_cast<std::uint32_t>(si.dwNumberOfProcessors);
        switch (si.wProcessorArchitecture) {
            case PROCESSOR_ARCHITECTURE_AMD64:
                info.architecture = "x86_64";
                break;
            case PROCESSOR_ARCHITECTURE_ARM64:
                info.architecture = "ARM64";
                break;
            case PROCESSOR_ARCHITECTURE_INTEL:
                info.architecture = "x86";
                break;
            default:
                info.architecture = "Unknown";
                break;
        }

        info.model_name = query_x86_brand_string();
        if (info.model_name.empty()) {
            info.model_name = "Unknown CPU (" + info.architecture + ")";
        }

        info.utilization_percent = sample_cpu_utilization();
        return info;
    }

    core::Result<SystemMemoryInfo> query_memory() override {
        MEMORYSTATUSEX status{};
        status.dwLength = sizeof(status);
        if (!GlobalMemoryStatusEx(&status)) {
            return core::Error::make(core::ErrorCode::HardwareUnavailable,
                                     "GlobalMemoryStatusEx failed",
                                     "Win32 error " + std::to_string(GetLastError()));
        }

        SystemMemoryInfo mem;
        mem.total_bytes = static_cast<std::uint64_t>(status.ullTotalPhys);
        mem.available_bytes = static_cast<std::uint64_t>(status.ullAvailPhys);
        mem.used_bytes = mem.total_bytes >= mem.available_bytes
                             ? mem.total_bytes - mem.available_bytes
                             : 0;
        mem.used_percent = mem.total_bytes > 0
                               ? (static_cast<double>(mem.used_bytes) * 100.0) /
                                     static_cast<double>(mem.total_bytes)
                               : 0.0;
        return mem;
    }

    core::Result<DiskInfo> query_disk(const std::filesystem::path& path) override {
        std::error_code ec;
        const auto abs_path = std::filesystem::absolute(path, ec);
        const auto target = ec ? path : abs_path;
        const auto sp = std::filesystem::space(target, ec);
        if (ec) {
            return core::Error::make(core::ErrorCode::IoError,
                                     "Failed to query disk space for " + target.string(),
                                     ec.message());
        }
        DiskInfo disk;
        disk.path = target.string();
        disk.total_bytes = static_cast<std::uint64_t>(sp.capacity);
        disk.available_bytes = static_cast<std::uint64_t>(sp.available);
        return disk;
    }

private:
    std::optional<double> sample_cpu_utilization() {
        std::lock_guard<std::mutex> lock(cpu_mutex_);

        FILETIME idle_ft{}, kernel_ft{}, user_ft{};
        if (!GetSystemTimes(&idle_ft, &kernel_ft, &user_ft)) {
            return std::nullopt;
        }

        const auto idle_now = filetime_to_u64(idle_ft);
        const auto kernel_now = filetime_to_u64(kernel_ft);
        const auto user_now = filetime_to_u64(user_ft);

        if (!has_prev_times_) {
            prev_idle_ = idle_now;
            prev_kernel_ = kernel_now;
            prev_user_ = user_now;
            has_prev_times_ = true;

            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (!GetSystemTimes(&idle_ft, &kernel_ft, &user_ft)) {
                return std::nullopt;
            }
            const auto idle_after = filetime_to_u64(idle_ft);
            const auto kernel_after = filetime_to_u64(kernel_ft);
            const auto user_after = filetime_to_u64(user_ft);

            const double util = compute_util(prev_idle_, prev_kernel_, prev_user_,
                                             idle_after, kernel_after, user_after);
            prev_idle_ = idle_after;
            prev_kernel_ = kernel_after;
            prev_user_ = user_after;
            return util;
        }

        const double util = compute_util(prev_idle_, prev_kernel_, prev_user_,
                                         idle_now, kernel_now, user_now);
        prev_idle_ = idle_now;
        prev_kernel_ = kernel_now;
        prev_user_ = user_now;
        return util;
    }

    static double compute_util(std::uint64_t idle1, std::uint64_t kernel1, std::uint64_t user1,
                               std::uint64_t idle2, std::uint64_t kernel2, std::uint64_t user2) {
        const std::uint64_t idle_delta = idle2 >= idle1 ? (idle2 - idle1) : 0;
        const std::uint64_t kernel_delta = kernel2 >= kernel1 ? (kernel2 - kernel1) : 0;
        const std::uint64_t user_delta = user2 >= user1 ? (user2 - user1) : 0;
        const std::uint64_t total = kernel_delta + user_delta;
        if (total == 0) {
            return 0.0;
        }
        const double busy = total >= idle_delta ? static_cast<double>(total - idle_delta) : 0.0;
        return std::clamp((busy * 100.0) / static_cast<double>(total), 0.0, 100.0);
    }

    std::mutex cpu_mutex_;
    bool has_prev_times_ = false;
    std::uint64_t prev_idle_ = 0;
    std::uint64_t prev_kernel_ = 0;
    std::uint64_t prev_user_ = 0;
};

#elif defined(__linux__)

class LinuxSystemMonitor final : public ISystemMonitor {
public:
    std::string os_name() override {
        struct utsname uts{};
        if (uname(&uts) == 0) {
            return std::string(uts.sysname) + " " + uts.release + " (" + uts.machine + ")";
        }
        return "Linux";
    }

    core::Result<CpuInfo> query_cpu() override {
        CpuInfo info;
        const long procs = sysconf(_SC_NPROCESSORS_ONLN);
        info.logical_cores = procs > 0 ? static_cast<std::uint32_t>(procs) : 1;

        struct utsname uts{};
        if (uname(&uts) == 0) {
            info.architecture = uts.machine;
        } else {
            info.architecture = "Unknown";
        }

        std::ifstream cpuinfo("/proc/cpuinfo");
        std::string line;
        while (std::getline(cpuinfo, line)) {
            if (line.rfind("model name", 0) == 0) {
                const auto pos = line.find(':');
                if (pos != std::string::npos) {
                    info.model_name = trim(line.substr(pos + 1));
                    break;
                }
            }
        }
        if (info.model_name.empty()) {
            info.model_name = "Unknown CPU (" + info.architecture + ")";
        }
        info.utilization_percent = sample_cpu_utilization();
        return info;
    }

    core::Result<SystemMemoryInfo> query_memory() override {
        std::ifstream meminfo("/proc/meminfo");
        if (!meminfo.is_open()) {
            return core::Error::make(core::ErrorCode::HardwareUnavailable,
                                     "Unable to open /proc/meminfo");
        }

        std::uint64_t total_kb = 0;
        std::uint64_t avail_kb = 0;
        std::string key;
        std::uint64_t val = 0;
        std::string unit;

        while (meminfo >> key >> val >> unit) {
            if (key == "MemTotal:") {
                total_kb = val;
            } else if (key == "MemAvailable:") {
                avail_kb = val;
            }
            std::string rest;
            std::getline(meminfo, rest);
        }

        if (total_kb == 0) {
            return core::Error::make(core::ErrorCode::HardwareUnavailable,
                                     "Failed to parse MemTotal from /proc/meminfo");
        }

        SystemMemoryInfo mem;
        mem.total_bytes = total_kb * 1024ULL;
        mem.available_bytes = avail_kb * 1024ULL;
        mem.used_bytes = mem.total_bytes >= mem.available_bytes
                             ? mem.total_bytes - mem.available_bytes
                             : 0;
        mem.used_percent = (static_cast<double>(mem.used_bytes) * 100.0) /
                           static_cast<double>(mem.total_bytes);
        return mem;
    }

    core::Result<DiskInfo> query_disk(const std::filesystem::path& path) override {
        std::error_code ec;
        const auto abs_path = std::filesystem::absolute(path, ec);
        const auto target = ec ? path : abs_path;
        const auto sp = std::filesystem::space(target, ec);
        if (ec) {
            return core::Error::make(core::ErrorCode::IoError,
                                     "Failed to query disk space for " + target.string(),
                                     ec.message());
        }
        DiskInfo disk;
        disk.path = target.string();
        disk.total_bytes = static_cast<std::uint64_t>(sp.capacity);
        disk.available_bytes = static_cast<std::uint64_t>(sp.available);
        return disk;
    }

private:
    static bool read_proc_stat(std::uint64_t& idle, std::uint64_t& total) {
        std::ifstream f("/proc/stat");
        std::string cpu_label;
        std::uint64_t user = 0, nice = 0, sys = 0, idl = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
        if (!(f >> cpu_label >> user >> nice >> sys >> idl >> iowait >> irq >> softirq >> steal)) {
            return false;
        }
        idle = idl + iowait;
        total = user + nice + sys + idl + iowait + irq + softirq + steal;
        return true;
    }

    std::optional<double> sample_cpu_utilization() {
        std::lock_guard<std::mutex> lock(cpu_mutex_);
        std::uint64_t idle1 = 0, total1 = 0;
        if (!read_proc_stat(idle1, total1)) {
            return std::nullopt;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        std::uint64_t idle2 = 0, total2 = 0;
        if (!read_proc_stat(idle2, total2)) {
            return std::nullopt;
        }
        const std::uint64_t total_delta = total2 >= total1 ? total2 - total1 : 0;
        const std::uint64_t idle_delta = idle2 >= idle1 ? idle2 - idle1 : 0;
        if (total_delta == 0) {
            return 0.0;
        }
        const double busy = total_delta >= idle_delta ? static_cast<double>(total_delta - idle_delta) : 0.0;
        return std::clamp((busy * 100.0) / static_cast<double>(total_delta), 0.0, 100.0);
    }

    std::mutex cpu_mutex_;
};

#endif

}  // namespace

std::unique_ptr<ISystemMonitor> create_system_monitor() {
#ifdef _WIN32
    return std::make_unique<WindowsSystemMonitor>();
#elif defined(__linux__)
    return std::make_unique<LinuxSystemMonitor>();
#else
    return nullptr;
#endif
}

}  // namespace axios::hardware
