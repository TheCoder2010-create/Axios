#include "axios/core/cli.hpp"
#include "axios/hardware/hardware_monitor.hpp"

#include <gtest/gtest.h>

namespace axios::hardware::testing {

namespace {

class UnavailableGpuMonitor final : public IGpuMonitor {
public:
    GpuSubsystemInfo query() override {
        GpuSubsystemInfo info;
        info.available = false;
        info.backend_name = "Mock NVML";
        info.unavailable_reason = "No GPU in test environment";
        return info;
    }
};

}  // namespace

TEST(HardwareMonitorTest, QueriesRealCpuAndMemory) {
    HardwareMonitor hw;
    auto snap = hw.snapshot(".");
    ASSERT_TRUE(snap.ok());

    EXPECT_FALSE(snap.value().os_name.empty());
    EXPECT_FALSE(snap.value().cpu.model_name.empty());
    EXPECT_GT(snap.value().cpu.logical_cores, 0U);
    if (snap.value().cpu.utilization_percent.has_value()) {
        EXPECT_GE(*snap.value().cpu.utilization_percent, 0.0);
        EXPECT_LE(*snap.value().cpu.utilization_percent, 100.0);
    }

    EXPECT_GT(snap.value().memory.total_bytes, 0U);
    EXPECT_LE(snap.value().memory.available_bytes, snap.value().memory.total_bytes);
    EXPECT_TRUE(snap.value().workspace_disk.has_value());
    EXPECT_GT(snap.value().workspace_disk->total_bytes, 0U);

    if (snap.value().gpu.available) {
        EXPECT_FALSE(snap.value().gpu.devices.empty());
        EXPECT_GT(snap.value().gpu.devices[0].vram_total_bytes, 0U);
        EXPECT_FALSE(snap.value().gpu.devices[0].architecture.empty());
    }
}

TEST(HardwareMonitorTest, StartsAndFormatsCleanlyWhenGpuUnavailable) {
    HardwareMonitor hw(create_system_monitor(), std::make_unique<UnavailableGpuMonitor>());
    auto snap = hw.snapshot(".");
    ASSERT_TRUE(snap.ok());
    EXPECT_FALSE(snap.value().gpu.available);
    const std::string formatted = HardwareMonitor::format_summary(snap.value());
    EXPECT_NE(formatted.find("Unavailable"), std::string::npos);
}

TEST(HardwareCliTest, HardwareSubcommandsWork) {
    const char* argv_hw[] = {"axios", "hardware"};
    EXPECT_EQ(core::CliApp::run(2, argv_hw), 0);

    const char* argv_gpu[] = {"axios", "hardware", "gpu"};
    EXPECT_EQ(core::CliApp::run(3, argv_gpu), 0);

    const char* argv_mem[] = {"axios", "hardware", "memory"};
    EXPECT_EQ(core::CliApp::run(3, argv_mem), 0);

    const char* argv_status[] = {"axios", "status"};
    EXPECT_EQ(core::CliApp::run(2, argv_status), 0);

    const char* argv_bad[] = {"axios", "hardware", "nonexistent"};
    EXPECT_NE(core::CliApp::run(3, argv_bad), 0);
}

}  // namespace axios::hardware::testing
