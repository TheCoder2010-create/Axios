#include "axios/core/runtime.hpp"

#include <filesystem>
#include <gtest/gtest.h>

namespace axios::core::testing {

class RuntimeTest : public ::testing::Test {
protected:
    void SetUp() override {
        temp_dir_ = std::filesystem::temp_directory_path() / "axios_test_runtime";
        std::filesystem::remove_all(temp_dir_);
    }

    void TearDown() override {
        std::filesystem::remove_all(temp_dir_);
    }

    std::filesystem::path temp_dir_;
};

TEST_F(RuntimeTest, InitializeAndShutdownLifecycle) {
    auto cfg = AxiosConfig::defaults();
    cfg.runtime.log_dir = (temp_dir_ / "logs").string();
    cfg.runtime.data_dir = (temp_dir_ / "data").string();
    cfg.runtime.models_dir = (temp_dir_ / "models").string();

    Runtime rt;
    EXPECT_EQ(rt.state(), RuntimeState::Uninitialized);

    ASSERT_TRUE(rt.initialize(cfg, false).ok());
    EXPECT_EQ(rt.state(), RuntimeState::Running);
    EXPECT_TRUE(rt.is_running());
    EXPECT_TRUE(std::filesystem::exists(cfg.runtime.log_dir));
    EXPECT_TRUE(std::filesystem::exists(cfg.runtime.data_dir));
    EXPECT_TRUE(std::filesystem::exists(cfg.runtime.models_dir));

    // Double initialization must fail cleanly
    auto second = rt.initialize(cfg, false);
    EXPECT_FALSE(second.ok());
    EXPECT_EQ(second.error().code, ErrorCode::AlreadyExists);

    rt.shutdown();
    EXPECT_EQ(rt.state(), RuntimeState::Stopped);
    EXPECT_FALSE(rt.is_running());
}

}  // namespace axios::core::testing
