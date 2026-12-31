#include "axios/core/cli.hpp"

#include <gtest/gtest.h>

namespace axios::core::testing {

TEST(CliParserTest, ParsesVersionFlag) {
    const char* argv[] = {"axios", "--version"};
    auto res = CliParser::parse(2, argv);
    ASSERT_TRUE(res.ok());
    EXPECT_TRUE(res.value().version_requested);
}

TEST(CliParserTest, ParsesConfigAndSubcommand) {
    const char* argv[] = {"axios", "--config", "custom.json", "--verbose", "config", "validate"};
    auto res = CliParser::parse(6, argv);
    ASSERT_TRUE(res.ok());
    EXPECT_EQ(res.value().config_path, "custom.json");
    EXPECT_TRUE(res.value().verbose);
    EXPECT_EQ(res.value().command, "config");
    EXPECT_EQ(res.value().subcommand, "validate");
}

TEST(CliParserTest, RejectsUnknownFlag) {
    const char* argv[] = {"axios", "--nonexistent"};
    auto res = CliParser::parse(2, argv);
    EXPECT_FALSE(res.ok());
    EXPECT_EQ(res.error().code, ErrorCode::InvalidArgument);
}

TEST(CliParserTest, RejectsMissingConfigArgument) {
    const char* argv[] = {"axios", "--config"};
    auto res = CliParser::parse(2, argv);
    EXPECT_FALSE(res.ok());
    EXPECT_EQ(res.error().code, ErrorCode::InvalidArgument);
}

TEST(CliAppTest, VersionCommandSucceeds) {
    const char* argv[] = {"axios", "version"};
    EXPECT_EQ(CliApp::run(2, argv), 0);
}

TEST(CliAppTest, UnknownCommandReturnsNonZero) {
    const char* argv[] = {"axios", "does_not_exist"};
    EXPECT_NE(CliApp::run(2, argv), 0);
}

}  // namespace axios::core::testing
