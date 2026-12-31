#include "axios/memory/memory_manager.hpp"

#include <gtest/gtest.h>

namespace axios::memory::testing {

namespace {

constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;
constexpr std::uint64_t kGiB = 1024ULL * 1024ULL * 1024ULL;

hardware::HardwareSnapshot make_rtx4050_snapshot(std::uint64_t free_vram_mb = 5600,
                                                 std::uint64_t avail_ram_mb = 8000) {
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
    hardware::GpuDeviceInfo dev;
    dev.index = 0;
    dev.name = "NVIDIA GeForce RTX 4050 Laptop GPU";
    dev.vram_total_bytes = 6141ULL * kMiB;
    dev.vram_free_bytes = free_vram_mb * kMiB;
    dev.vram_used_bytes = dev.vram_total_bytes - dev.vram_free_bytes;
    hw.gpu.devices.push_back(dev);
    return hw;
}

}  // namespace

TEST(MemoryManagerTest, ComputesBudgetRespectingReserves) {
    core::MemoryConfig cfg;
    cfg.max_vram_mb = 5120;
    cfg.vram_reserve_mb = 512;
    cfg.max_ram_mb = 8192;
    cfg.ram_reserve_mb = 2048;

    MemoryManager mgr(cfg);
    const auto hw = make_rtx4050_snapshot(5600, 8000);
    const auto b = mgr.compute_budget(hw);

    // min(5600 - 512 = 5088, 5120) = 5088 MiB
    EXPECT_EQ(b.usable_vram_bytes, 5088ULL * kMiB);
    // min(8000 - 2048 = 5952, 8192) = 5952 MiB
    EXPECT_EQ(b.usable_ram_bytes, 5952ULL * kMiB);
}

TEST(MemoryManagerTest, SmallModelFitsFullyOnGpu) {
    core::MemoryConfig cfg;
    MemoryManager mgr(cfg);
    const auto hw = make_rtx4050_snapshot(5600, 8000);

    ModelMemoryRequest req;
    req.file_size_bytes = 2ULL * kGiB;
    req.layer_count = 24;
    req.context_length = 2048;
    req.embedding_size = 2048;
    req.requested_gpu_layers = -1;

    const auto est = mgr.estimate_model(req, hw);
    EXPECT_TRUE(est.fits_fully_on_gpu);
    EXPECT_TRUE(est.fits_in_budget);
    EXPECT_EQ(est.recommended_gpu_layers, 24);
    EXPECT_GT(est.estimated_vram_bytes, 2ULL * kGiB);
    EXPECT_TRUE(est.alternatives.empty());
}

TEST(MemoryManagerTest, MediumModelUsesHybridCpuGpuOffload) {
    core::MemoryConfig cfg;
    MemoryManager mgr(cfg);
    const auto hw = make_rtx4050_snapshot(5600, 9000);

    // ~6.5 GiB model won't fit fully in ~5 GiB VRAM, should split across GPU & RAM
    ModelMemoryRequest req;
    req.file_size_bytes = 6500ULL * kMiB;
    req.layer_count = 32;
    req.context_length = 2048;
    req.embedding_size = 4096;
    req.requested_gpu_layers = -1;

    const auto est = mgr.estimate_model(req, hw);
    EXPECT_FALSE(est.fits_fully_on_gpu);
    EXPECT_TRUE(est.fits_in_budget);
    EXPECT_GT(est.recommended_gpu_layers, 0);
    EXPECT_LT(est.recommended_gpu_layers, 32);
    EXPECT_NE(est.placement_summary.find("Hybrid"), std::string::npos);
}

TEST(MemoryManagerTest, OversizedModelIsRejectedWithAlternatives) {
    core::MemoryConfig cfg;
    cfg.max_ram_mb = 8192;
    MemoryManager mgr(cfg);
    const auto hw = make_rtx4050_snapshot(5600, 8000);

    // 20 GiB model cannot fit in 5 GiB VRAM + 6 GiB usable RAM
    ModelMemoryRequest req;
    req.file_size_bytes = 20ULL * kGiB;
    req.layer_count = 40;
    req.context_length = 4096;
    req.embedding_size = 5120;

    const auto est = mgr.estimate_model(req, hw);
    EXPECT_FALSE(est.fits_in_budget);
    EXPECT_FALSE(est.alternatives.empty());
}

TEST(MemoryManagerTest, TracksAllocationsAndSuggestsLruEviction) {
    core::MemoryConfig cfg;
    MemoryManager mgr(cfg);

    ModelAllocation a1{"m1", "m1.gguf", 2000ULL * kMiB, 256ULL * kMiB, 24, 2048, 100, false};
    ModelAllocation a2{"m2", "m2.gguf", 2000ULL * kMiB, 256ULL * kMiB, 24, 2048, 200, true};
    ModelAllocation a3{"m3", "m3.gguf", 1000ULL * kMiB, 128ULL * kMiB, 12, 2048, 50, false};

    ASSERT_TRUE(mgr.track_allocation(a1).ok());
    ASSERT_TRUE(mgr.track_allocation(a2).ok());
    ASSERT_TRUE(mgr.track_allocation(a3).ok());

    // m3 is inactive and oldest (50 < 100); m2 is active so must not be evicted
    auto evict = mgr.suggest_eviction(1500ULL * kMiB, 0);
    ASSERT_TRUE(evict.has_value());
    EXPECT_EQ(*evict, "m3");

    EXPECT_TRUE(mgr.release_allocation("m3"));
    EXPECT_EQ(mgr.allocations().size(), 2U);
}

TEST(MemoryManagerTest, DetectsMemoryPressureLevels) {
    auto hw = make_rtx4050_snapshot(300, 1000);
    EXPECT_EQ(MemoryManager::detect_vram_pressure(hw), MemoryPressureLevel::Critical);
    EXPECT_EQ(MemoryManager::detect_ram_pressure(hw), MemoryPressureLevel::Critical);

    auto hw_ok = make_rtx4050_snapshot(5000, 10000);
    EXPECT_EQ(MemoryManager::detect_vram_pressure(hw_ok), MemoryPressureLevel::Normal);
    EXPECT_EQ(MemoryManager::detect_ram_pressure(hw_ok), MemoryPressureLevel::Normal);
}

}  // namespace axios::memory::testing
