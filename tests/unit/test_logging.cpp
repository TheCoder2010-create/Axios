#include "axios/core/logging.hpp"

#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <string>

namespace axios::core::testing {

class LoggingTest : public ::testing::Test {
protected:
    void SetUp() override {
        temp_dir_ = std::filesystem::temp_directory_path() / "axios_test_logging";
        std::filesystem::remove_all(temp_dir_);
    }

    void TearDown() override {
        Logging::shutdown();
        std::filesystem::remove_all(temp_dir_);
    }

    std::filesystem::path temp_dir_;
};

TEST_F(LoggingTest, ParseValidAndInvalidLogLevels) {
    EXPECT_TRUE(parse_log_level("INFO").ok());
    EXPECT_EQ(parse_log_level("debug").value(), LogLevel::Debug);
    EXPECT_FALSE(parse_log_level("verbose_invalid").ok());
}

TEST_F(LoggingTest, WritesLogFileOnInitAndLog) {
    ASSERT_TRUE(Logging::init(temp_dir_, LogLevel::Info, false).ok());
    EXPECT_TRUE(Logging::is_initialized());

    AXIOS_LOG_INFO("Phase 1 test log entry");
    Logging::shutdown();
    EXPECT_FALSE(Logging::is_initialized());

    const auto log_path = temp_dir_ / "axios.log";
    ASSERT_TRUE(std::filesystem::exists(log_path));

    std::ifstream in(log_path);
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_NE(content.find("Phase 1 test log entry"), std::string::npos);
}

}  // namespace axios::core::testing
