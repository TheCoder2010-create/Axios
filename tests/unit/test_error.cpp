#include "axios/core/error.hpp"

#include <gtest/gtest.h>

namespace axios::core::testing {

TEST(ErrorTest, ResultHoldsValue) {
    Result<int> res = 42;
    EXPECT_TRUE(res.ok());
    EXPECT_TRUE(static_cast<bool>(res));
    EXPECT_EQ(res.value(), 42);
    EXPECT_EQ(res.value_or(0), 42);
}

TEST(ErrorTest, ResultHoldsErrorAndThrowsOnValueAccess) {
    Result<int> res = Error::make(ErrorCode::ConfigError, "bad value", "field x");
    EXPECT_FALSE(res.ok());
    EXPECT_EQ(res.value_or(99), 99);
    EXPECT_EQ(res.error().code, ErrorCode::ConfigError);
    EXPECT_EQ(res.error().format(), "[CONFIG_ERROR] bad value (field x)");
    EXPECT_THROW((void)res.value(), std::runtime_error);
}

TEST(ErrorTest, StatusOkAndFailure) {
    auto ok = Status::Ok();
    EXPECT_TRUE(ok.ok());

    Status err = Error::make(ErrorCode::IoError, "disk full");
    EXPECT_FALSE(err.ok());
    EXPECT_EQ(err.error().code, ErrorCode::IoError);
}

}  // namespace axios::core::testing
