#include "axios/terminal/dashboard.hpp"

#include <gtest/gtest.h>

namespace axios::terminal::testing {

TEST(DashboardTest, CollectsLiveStateWithoutBlocking) {
    auto cfg = core::AxiosConfig::defaults();
    Dashboard dash(cfg);
    const auto st = dash.collect_state();
    EXPECT_FALSE(st.version_banner.empty());
    EXPECT_TRUE(st.has_hardware);
    EXPECT_GT(st.hardware.cpu.logical_cores, 0U);
    EXPECT_GT(st.hardware.memory.total_bytes, 0U);
}

}  // namespace axios::terminal::testing
