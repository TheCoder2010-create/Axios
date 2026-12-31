#include "axios/core/config.hpp"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>

namespace axios::core::testing {

class ConfigTest : public ::testing::Test {
protected:
    void SetUp() override {
        temp_dir_ = std::filesystem::temp_directory_path() / "axios_test_config";
        std::filesystem::remove_all(temp_dir_);
        std::filesystem::create_directories(temp_dir_);
    }

    void TearDown() override {
        std::filesystem::remove_all(temp_dir_);
    }

    std::filesystem::path temp_dir_;
};

TEST_F(ConfigTest, DefaultsAreValid) {
    auto cfg = AxiosConfig::defaults();
    EXPECT_TRUE(ConfigLoader::validate(cfg).ok());
}

TEST_F(ConfigTest, SaveAndLoadRoundTrip) {
    auto cfg = AxiosConfig::defaults();
    cfg.runtime.log_level = "debug";
    cfg.memory.max_vram_mb = 4096;
    cfg.inference.default_context_length = 2048;

    const auto path = temp_dir_ / "axios.json";
    ASSERT_TRUE(ConfigLoader::save_to_file(cfg, path).ok());

    auto loaded = ConfigLoader::load_from_file(path);
    ASSERT_TRUE(loaded.ok());
    EXPECT_EQ(loaded.value().runtime.log_level, "debug");
    EXPECT_EQ(loaded.value().memory.max_vram_mb, 4096U);
    EXPECT_EQ(loaded.value().inference.default_context_length, 2048U);
}

TEST_F(ConfigTest, LoadMissingFileReturnsNotFound) {
    auto loaded = ConfigLoader::load_from_file(temp_dir_ / "missing.json");
    EXPECT_FALSE(loaded.ok());
    EXPECT_EQ(loaded.error().code, ErrorCode::NotFound);
}

TEST_F(ConfigTest, LoadOrDefaultReturnsDefaultsWhenMissing) {
    auto loaded = ConfigLoader::load_or_default(temp_dir_ / "missing.json");
    ASSERT_TRUE(loaded.ok());
    EXPECT_TRUE(loaded.value().loaded_from.empty());
}

TEST_F(ConfigTest, LoadMalformedJsonFails) {
    const auto path = temp_dir_ / "bad.json";
    std::ofstream out(path);
    out << "{ not valid json";
    out.close();

    auto loaded = ConfigLoader::load_from_file(path);
    EXPECT_FALSE(loaded.ok());
    EXPECT_EQ(loaded.error().code, ErrorCode::ConfigError);
}

TEST_F(ConfigTest, InvalidLogLevelFailsValidation) {
    auto cfg = AxiosConfig::defaults();
    cfg.runtime.log_level = "loud";
    auto s = ConfigLoader::validate(cfg);
    EXPECT_FALSE(s.ok());
    EXPECT_EQ(s.error().code, ErrorCode::InvalidArgument);
}

TEST_F(ConfigTest, ReserveExceedingMaxVramFailsValidation) {
    auto cfg = AxiosConfig::defaults();
    cfg.memory.max_vram_mb = 1024;
    cfg.memory.vram_reserve_mb = 1024;
    auto s = ConfigLoader::validate(cfg);
    EXPECT_FALSE(s.ok());
    EXPECT_EQ(s.error().code, ErrorCode::ConfigError);
}

}  // namespace axios::core::testing
