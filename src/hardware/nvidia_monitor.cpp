#include "axios/hardware/hardware_monitor.hpp"

#include <array>
#include <cstdint>
#include <mutex>
#include <string>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#endif

namespace axios::hardware {

namespace {

std::string classify_nvidia_architecture(int major, int minor) {
    if (major == 7 && minor == 0) return "Volta";
    if (major == 7 && minor >= 5) return "Turing (GTX 16xx / RTX 20xx)";
    if (major == 8 && minor == 0) return "Ampere (A100)";
    if (major == 8 && minor == 6) return "Ampere (RTX 30xx)";
    if (major == 8 && minor == 7) return "Ampere (Orin)";
    if (major == 8 && minor == 9) return "Ada Lovelace (RTX 40xx)";
    if (major == 9) return "Hopper (H100 / H200)";
    if (major == 10) return "Blackwell (B100 / B200)";
    if (major >= 12) return "Blackwell (RTX 50xx)";
    if (major == 6) return "Pascal (GTX 10xx)";
    if (major == 5) return "Maxwell";
    return "NVIDIA SM " + std::to_string(major) + "." + std::to_string(minor);
}
// Dynamic loading ensures AXIOS starts cleanly even when NVIDIA drivers are not installed.
using nvmlReturn_t = int;
using nvmlDevice_t = struct nvmlDevice_st*;

constexpr nvmlReturn_t kNvmlSuccess = 0;
constexpr unsigned int kNvmlTemperatureGpu = 0;

struct NvmlMemory {
    unsigned long long total;
    unsigned long long free;
    unsigned long long used;
};

struct NvmlUtilization {
    unsigned int gpu;
    unsigned int memory;
};

using FnNvmlInitV2 = nvmlReturn_t (*)();
using FnNvmlShutdown = nvmlReturn_t (*)();
using FnNvmlErrorString = const char* (*)(nvmlReturn_t);
using FnNvmlSystemGetDriverVersion = nvmlReturn_t (*)(char*, unsigned int);
using FnNvmlSystemGetCudaDriverVersionV2 = nvmlReturn_t (*)(int*);
using FnNvmlDeviceGetCountV2 = nvmlReturn_t (*)(unsigned int*);
using FnNvmlDeviceGetHandleByIndexV2 = nvmlReturn_t (*)(unsigned int, nvmlDevice_t*);
using FnNvmlDeviceGetName = nvmlReturn_t (*)(nvmlDevice_t, char*, unsigned int);
using FnNvmlDeviceGetUUID = nvmlReturn_t (*)(nvmlDevice_t, char*, unsigned int);
using FnNvmlDeviceGetCudaComputeCapability = nvmlReturn_t (*)(nvmlDevice_t, int*, int*);
using FnNvmlDeviceGetMemoryInfo = nvmlReturn_t (*)(nvmlDevice_t, NvmlMemory*);
using FnNvmlDeviceGetUtilizationRates = nvmlReturn_t (*)(nvmlDevice_t, NvmlUtilization*);
using FnNvmlDeviceGetTemperature = nvmlReturn_t (*)(nvmlDevice_t, unsigned int, unsigned int*);
using FnNvmlDeviceGetPowerUsage = nvmlReturn_t (*)(nvmlDevice_t, unsigned int*);
using FnNvmlDeviceGetEnforcedPowerLimit = nvmlReturn_t (*)(nvmlDevice_t, unsigned int*);

class NvmlDynamicLibrary {
public:
    NvmlDynamicLibrary() = default;
    ~NvmlDynamicLibrary() { unload(); }

    NvmlDynamicLibrary(const NvmlDynamicLibrary&) = delete;
    NvmlDynamicLibrary& operator=(const NvmlDynamicLibrary&) = delete;

    bool load(std::string& error_out) {
        if (loaded_) {
            return true;
        }
#ifdef _WIN32
        handle_ = LoadLibraryA("nvml.dll");
        if (!handle_) {
            error_out = "nvml.dll not found (NVIDIA driver may not be installed)";
            return false;
        }
#elif defined(__linux__)
        handle_ = dlopen("libnvidia-ml.so.1", RTLD_LAZY);
        if (!handle_) {
            error_out = "libnvidia-ml.so.1 not found";
            return false;
        }
#else
        error_out = "NVML not supported on this platform";
        return false;
#endif

        auto resolve = [this](const char* name) -> void* {
#ifdef _WIN32
            return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(handle_), name));
#elif defined(__linux__)
            return dlsym(handle_, name);
#else
            return nullptr;
#endif
        };

        init_v2 = reinterpret_cast<FnNvmlInitV2>(resolve("nvmlInit_v2"));
        shutdown = reinterpret_cast<FnNvmlShutdown>(resolve("nvmlShutdown"));
        error_string = reinterpret_cast<FnNvmlErrorString>(resolve("nvmlErrorString"));
        sys_driver_version = reinterpret_cast<FnNvmlSystemGetDriverVersion>(resolve("nvmlSystemGetDriverVersion"));
        sys_cuda_version_v2 = reinterpret_cast<FnNvmlSystemGetCudaDriverVersionV2>(resolve("nvmlSystemGetCudaDriverVersion_v2"));
        device_get_count_v2 = reinterpret_cast<FnNvmlDeviceGetCountV2>(resolve("nvmlDeviceGetCount_v2"));
        device_get_handle_v2 = reinterpret_cast<FnNvmlDeviceGetHandleByIndexV2>(resolve("nvmlDeviceGetHandleByIndex_v2"));
        device_get_name = reinterpret_cast<FnNvmlDeviceGetName>(resolve("nvmlDeviceGetName"));
        device_get_uuid = reinterpret_cast<FnNvmlDeviceGetUUID>(resolve("nvmlDeviceGetUUID"));
        device_get_cc = reinterpret_cast<FnNvmlDeviceGetCudaComputeCapability>(
            resolve("nvmlDeviceGetCudaComputeCapability"));
        device_get_memory = reinterpret_cast<FnNvmlDeviceGetMemoryInfo>(resolve("nvmlDeviceGetMemoryInfo"));
        device_get_util = reinterpret_cast<FnNvmlDeviceGetUtilizationRates>(resolve("nvmlDeviceGetUtilizationRates"));
        device_get_temp = reinterpret_cast<FnNvmlDeviceGetTemperature>(resolve("nvmlDeviceGetTemperature"));
        device_get_power = reinterpret_cast<FnNvmlDeviceGetPowerUsage>(resolve("nvmlDeviceGetPowerUsage"));
        device_get_power_limit = reinterpret_cast<FnNvmlDeviceGetEnforcedPowerLimit>(resolve("nvmlDeviceGetEnforcedPowerLimit"));

        if (!init_v2 || !shutdown || !device_get_count_v2 || !device_get_handle_v2 ||
            !device_get_name || !device_get_memory) {
            error_out = "Required NVML symbols missing from library";
            unload();
            return false;
        }

        const nvmlReturn_t rc = init_v2();
        if (rc != kNvmlSuccess) {
            error_out = std::string("nvmlInit_v2 failed: ") +
                        (error_string ? error_string(rc) : std::to_string(rc));
            unload();
            return false;
        }

        initialized_ = true;
        loaded_ = true;
        return true;
    }

    void unload() {
        if (initialized_ && shutdown) {
            shutdown();
            initialized_ = false;
        }
        if (handle_) {
#ifdef _WIN32
            FreeLibrary(static_cast<HMODULE>(handle_));
#elif defined(__linux__)
            dlclose(handle_);
#endif
            handle_ = nullptr;
        }
        loaded_ = false;
    }

    FnNvmlInitV2 init_v2 = nullptr;
    FnNvmlShutdown shutdown = nullptr;
    FnNvmlErrorString error_string = nullptr;
    FnNvmlSystemGetDriverVersion sys_driver_version = nullptr;
    FnNvmlSystemGetCudaDriverVersionV2 sys_cuda_version_v2 = nullptr;
    FnNvmlDeviceGetCountV2 device_get_count_v2 = nullptr;
    FnNvmlDeviceGetHandleByIndexV2 device_get_handle_v2 = nullptr;
    FnNvmlDeviceGetName device_get_name = nullptr;
    FnNvmlDeviceGetUUID device_get_uuid = nullptr;
    FnNvmlDeviceGetCudaComputeCapability device_get_cc = nullptr;
    FnNvmlDeviceGetMemoryInfo device_get_memory = nullptr;
    FnNvmlDeviceGetUtilizationRates device_get_util = nullptr;
    FnNvmlDeviceGetTemperature device_get_temp = nullptr;
    FnNvmlDeviceGetPowerUsage device_get_power = nullptr;
    FnNvmlDeviceGetEnforcedPowerLimit device_get_power_limit = nullptr;

private:
    void* handle_ = nullptr;
    bool loaded_ = false;
    bool initialized_ = false;
};

class NvidiaNvmlMonitor final : public IGpuMonitor {
public:
    GpuSubsystemInfo query() override {
        std::lock_guard<std::mutex> lock(mutex_);

        GpuSubsystemInfo result;
        result.backend_name = "NVIDIA NVML";

        std::string load_err;
        if (!nvml_.load(load_err)) {
            result.available = false;
            result.unavailable_reason = load_err;
            return result;
        }

        if (nvml_.sys_driver_version) {
            std::array<char, 80> drv{};
            if (nvml_.sys_driver_version(drv.data(), static_cast<unsigned int>(drv.size())) == kNvmlSuccess) {
                result.driver_version = drv.data();
            }
        }

        if (nvml_.sys_cuda_version_v2) {
            int cuda_ver = 0;
            if (nvml_.sys_cuda_version_v2(&cuda_ver) == kNvmlSuccess && cuda_ver > 0) {
                result.cuda_driver_version_major = cuda_ver / 1000;
                result.cuda_driver_version_minor = (cuda_ver % 1000) / 10;
            }
        }

        unsigned int count = 0;
        const nvmlReturn_t count_rc = nvml_.device_get_count_v2(&count);
        if (count_rc != kNvmlSuccess) {
            result.available = false;
            result.unavailable_reason = "nvmlDeviceGetCount_v2 failed";
            return result;
        }

        if (count == 0) {
            result.available = false;
            result.unavailable_reason = "No NVIDIA GPUs detected";
            return result;
        }

        result.available = true;
        for (unsigned int i = 0; i < count; ++i) {
            nvmlDevice_t dev = nullptr;
            if (nvml_.device_get_handle_v2(i, &dev) != kNvmlSuccess || !dev) {
                continue;
            }

            GpuDeviceInfo info;
            info.index = i;

            std::array<char, 96> name{};
            if (nvml_.device_get_name(dev, name.data(), static_cast<unsigned int>(name.size())) == kNvmlSuccess) {
                info.name = name.data();
            } else {
                info.name = "NVIDIA GPU";
            }

            if (nvml_.device_get_uuid) {
                std::array<char, 96> uuid{};
                if (nvml_.device_get_uuid(dev, uuid.data(), static_cast<unsigned int>(uuid.size())) == kNvmlSuccess) {
                    info.uuid = uuid.data();
                }
            }

            if (nvml_.device_get_cc) {
                int cc_major = 0, cc_minor = 0;
                if (nvml_.device_get_cc(dev, &cc_major, &cc_minor) == kNvmlSuccess) {
                    info.cuda_compute_major = cc_major;
                    info.cuda_compute_minor = cc_minor;
                    info.architecture = classify_nvidia_architecture(cc_major, cc_minor);
                }
            }

            NvmlMemory mem{};
            if (nvml_.device_get_memory(dev, &mem) == kNvmlSuccess) {
                info.vram_total_bytes = static_cast<std::uint64_t>(mem.total);
                info.vram_used_bytes = static_cast<std::uint64_t>(mem.used);
                info.vram_free_bytes = static_cast<std::uint64_t>(mem.free);
            }

            if (nvml_.device_get_util) {
                NvmlUtilization util{};
                if (nvml_.device_get_util(dev, &util) == kNvmlSuccess) {
                    info.gpu_utilization_percent = util.gpu;
                    info.memory_utilization_percent = util.memory;
                }
            }

            if (nvml_.device_get_temp) {
                unsigned int temp = 0;
                if (nvml_.device_get_temp(dev, kNvmlTemperatureGpu, &temp) == kNvmlSuccess) {
                    info.temperature_celsius = temp;
                }
            }

            if (nvml_.device_get_power) {
                unsigned int mw = 0;
                if (nvml_.device_get_power(dev, &mw) == kNvmlSuccess) {
                    info.power_usage_watts = static_cast<double>(mw) / 1000.0;
                }
            }

            if (nvml_.device_get_power_limit) {
                unsigned int limit_mw = 0;
                if (nvml_.device_get_power_limit(dev, &limit_mw) == kNvmlSuccess) {
                    info.power_limit_watts = static_cast<double>(limit_mw) / 1000.0;
                }
            }

            result.devices.push_back(std::move(info));
        }

        return result;
    }

private:
    std::mutex mutex_;
    NvmlDynamicLibrary nvml_;
};

}  // namespace

std::unique_ptr<IGpuMonitor> create_nvidia_gpu_monitor() {
    return std::make_unique<NvidiaNvmlMonitor>();
}

}  // namespace axios::hardware
