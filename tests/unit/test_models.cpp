#include "axios/models/model_manager.hpp"

#include <atomic>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

namespace axios::models::testing {

namespace {

class StubBackend final : public inference::IInferenceBackend {
public:
    std::string name() const override { return "StubBackend"; }
    bool supports_gpu() const override { return true; }
    core::Status initialize() override {
        initialized_ = true;
        return core::Status::Ok();
    }
    void shutdown() override { initialized_ = false; loaded_ = false; }
    core::Status load_model(const inference::ModelLoadParams& params) override {
        if (!initialized_) return core::Error::make(core::ErrorCode::BackendError, "not init");
        last_params_ = params;
        loaded_ = true;
        return core::Status::Ok();
    }
    core::Status unload_model() override {
        loaded_ = false;
        return core::Status::Ok();
    }
    bool is_model_loaded() const override { return loaded_; }
    inference::ExecutionStatus status() const override {
        return loaded_ ? inference::ExecutionStatus::Ready : inference::ExecutionStatus::Idle;
    }
    core::Result<inference::ModelMetadata> metadata() const override {
        return inference::ModelMetadata{};
    }
    std::int32_t active_gpu_layers() const override { return last_params_.n_gpu_layers; }
    core::Result<inference::GenerationResult> generate(
        const inference::GenerationParams&, std::atomic<bool>&) override {
        return inference::GenerationResult{};
    }

    inference::ModelLoadParams last_params_;
    bool initialized_ = false;
    bool loaded_ = false;
};

class StubSysMonitor final : public hardware::ISystemMonitor {
public:
    std::string os_name() override { return "TestOS"; }
    core::Result<hardware::CpuInfo> query_cpu() override {
        return hardware::CpuInfo{"TestCPU", "x86_64", 8, 10.0};
    }
    core::Result<hardware::SystemMemoryInfo> query_memory() override {
        constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;
        return hardware::SystemMemoryInfo{16000ULL * kMiB, 10000ULL * kMiB, 6000ULL * kMiB, 37.5};
    }
    core::Result<hardware::DiskInfo> query_disk(const std::filesystem::path& p) override {
        return hardware::DiskInfo{p.string(), 100ULL << 30, 50ULL << 30};
    }
};

class StubGpuMonitor final : public hardware::IGpuMonitor {
public:
    hardware::GpuSubsystemInfo query() override {
        constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;
        hardware::GpuSubsystemInfo gpu;
        gpu.available = true;
        gpu.backend_name = "StubNVML";
        hardware::GpuDeviceInfo dev;
        dev.index = 0;
        dev.name = "Stub RTX 4050";
        dev.vram_total_bytes = 6141ULL * kMiB;
        dev.vram_free_bytes = 5500ULL * kMiB;
        dev.vram_used_bytes = 641ULL * kMiB;
        gpu.devices.push_back(dev);
        return gpu;
    }
};

class ModelManagerTest : public ::testing::Test {
protected:
    void SetUp() override {
        temp_dir_ = std::filesystem::temp_directory_path() / "axios_test_models";
        std::filesystem::remove_all(temp_dir_);
        std::filesystem::create_directories(temp_dir_);
    }

    void TearDown() override {
        std::filesystem::remove_all(temp_dir_);
    }

    std::filesystem::path write_fake_gguf(const std::string& filename, std::size_t size_bytes) {
        const auto path = temp_dir_ / filename;
        std::ofstream f(path, std::ios::binary);
        f.write("GGUF", 4);
        std::string pad(size_bytes > 4 ? size_bytes - 4 : 4, '\0');
        f.write(pad.data(), static_cast<std::streamsize>(pad.size()));
        return path;
    }

    std::filesystem::path temp_dir_;
};

}  // namespace

TEST_F(ModelManagerTest, RejectsNonGgufFile) {
    const auto bad_path = temp_dir_ / "not_a_model.gguf";
    std::ofstream f(bad_path);
    f << "NOT_GGUF_DATA";
    f.close();

    core::MemoryConfig mem_cfg;
    memory::MemoryManager mem_mgr(mem_cfg);
    hardware::HardwareMonitor hw(std::make_unique<StubSysMonitor>(),
                                 std::make_unique<StubGpuMonitor>());
    StubBackend backend;
    ModelManager mgr(temp_dir_ / "models.json", core::InferenceConfig{}, mem_mgr, hw, backend);

    auto res = mgr.register_model(bad_path, "bad");
    EXPECT_FALSE(res.ok());
    EXPECT_EQ(res.error().code, core::ErrorCode::InvalidArgument);
}

TEST_F(ModelManagerTest, RegisterInspectLoadSwitchUnloadLifecycle) {
    const auto m1 = write_fake_gguf("tiny-q4.gguf", 1024 * 1024);
    const auto m2 = write_fake_gguf("small-q4.gguf", 2048 * 1024);

    core::MemoryConfig mem_cfg;
    memory::MemoryManager mem_mgr(mem_cfg);
    hardware::HardwareMonitor hw(std::make_unique<StubSysMonitor>(),
                                 std::make_unique<StubGpuMonitor>());
    StubBackend backend;

    const auto reg_path = temp_dir_ / "models.json";
    ModelManager mgr(reg_path, core::InferenceConfig{}, mem_mgr, hw, backend);

    auto r1 = mgr.register_model(m1, "tiny");
    ASSERT_TRUE(r1.ok());
    auto r2 = mgr.register_model(m2, "small");
    ASSERT_TRUE(r2.ok());
    EXPECT_EQ(mgr.list_models().size(), 2U);

    // Inspect by alias
    auto est = mgr.inspect_model("tiny");
    ASSERT_TRUE(est.ok());
    EXPECT_TRUE(est.value().fits_in_budget);

    // Load by alias
    ASSERT_TRUE(mgr.load_model("tiny").ok());
    EXPECT_TRUE(backend.is_model_loaded());
    EXPECT_EQ(mgr.active_model_id().value_or(""), "tiny-q4");
    EXPECT_EQ(mem_mgr.allocations().size(), 1U);

    // Switch to second model
    ASSERT_TRUE(mgr.switch_model("small").ok());
    EXPECT_EQ(mgr.active_model_id().value_or(""), "small-q4");
    EXPECT_EQ(mem_mgr.allocations().size(), 1U);

    // Unload
    ASSERT_TRUE(mgr.unload_model().ok());
    EXPECT_FALSE(backend.is_model_loaded());
    EXPECT_FALSE(mgr.active_model_id().has_value());
    EXPECT_TRUE(mem_mgr.allocations().empty());
}

}  // namespace axios::models::testing
