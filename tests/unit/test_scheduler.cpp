#include "axios/scheduler/scheduler.hpp"

#include <gtest/gtest.h>

namespace axios::scheduler::testing {

namespace {

constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;
constexpr std::uint64_t kGiB = 1024ULL * 1024ULL * 1024ULL;

hardware::HardwareSnapshot make_hw(std::uint64_t free_vram_mb, std::uint64_t avail_ram_mb) {
    hardware::HardwareSnapshot hw;
    hw.os_name = "Windows (x64)";
    hw.cpu.model_name = "Intel Core 5 210H";
    hw.cpu.logical_cores = 12;
    hw.memory.total_bytes = 16000ULL * kMiB;
    hw.memory.available_bytes = avail_ram_mb * kMiB;
    hw.memory.used_bytes = hw.memory.total_bytes - hw.memory.available_bytes;
    hw.memory.used_percent =
        (static_cast<double>(hw.memory.used_bytes) * 100.0) / hw.memory.total_bytes;

    hw.gpu.available = true;
    hw.gpu.backend_name = "NVIDIA NVML";
    hw.gpu.devices.push_back(hardware::GpuDeviceInfo{
        0, "RTX 4050", "", 6141ULL * kMiB, (6141ULL - free_vram_mb) * kMiB, free_vram_mb * kMiB});
    return hw;
}

}  // namespace

TEST(SchedulerTest, RecommendsFullGpuWhenModelFits) {
    core::MemoryConfig mcfg;
    memory::MemoryManager mem(mcfg);
    ResourceScheduler sched(core::InferenceConfig{}, mem);

    ScheduleRequest req;
    req.model_id = "small-q4";
    req.memory_request = {2ULL * kGiB, 24, 2048, 2048, -1, true};

    const auto dec = sched.schedule(req, make_hw(5600, 9000));
    EXPECT_EQ(dec.action, ScheduleAction::RunFullGpu);
    EXPECT_EQ(dec.recommended_gpu_layers, 24);
    EXPECT_FALSE(dec.explanation.empty());
}

TEST(SchedulerTest, RecommendsEvictAndRunWhenInactiveModelBlocksBudget) {
    core::MemoryConfig mcfg;
    mcfg.max_vram_mb = 5120;
    memory::MemoryManager mem(mcfg);
    ASSERT_TRUE(mem.track_allocation({"old-model", "old.gguf", 4500ULL * kMiB, 256ULL * kMiB, 32, 2048, 10, false}).ok());

    ResourceScheduler sched(core::InferenceConfig{}, mem);
    ScheduleRequest req;
    req.model_id = "new-model";
    req.memory_request = {2ULL * kGiB, 24, 2048, 2048, -1, true};

    // Remaining configured VRAM is 5120 - 4500 = 620 MiB, while RAM is also tight
    const auto dec = sched.schedule(req, make_hw(1000, 2500));
    EXPECT_EQ(dec.action, ScheduleAction::EvictAndRun);
    EXPECT_EQ(dec.evict_model_id.value_or(""), "old-model");
}

TEST(SchedulerTest, RejectsOversizedModelWithExplanation) {
    core::MemoryConfig mcfg;
    memory::MemoryManager mem(mcfg);
    ResourceScheduler sched(core::InferenceConfig{}, mem);

    ScheduleRequest req;
    req.model_id = "huge-70b";
    req.memory_request = {40ULL * kGiB, 80, 4096, 8192, -1, true};

    const auto dec = sched.schedule(req, make_hw(5600, 8000));
    EXPECT_EQ(dec.action, ScheduleAction::Reject);
    EXPECT_FALSE(dec.explanation.empty());
    EXPECT_FALSE(dec.alternatives.empty());
}

}  // namespace axios::scheduler::testing
