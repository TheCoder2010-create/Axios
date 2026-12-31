#include "axios/core/runtime_api.hpp"
#include "axios/terminal/dashboard.hpp"
#include "axios/terminal/theme.hpp"

#include <gtest/gtest.h>

namespace axios::terminal::testing {

TEST(DashboardTest, CollectsLiveStateViaRuntimeService) {
    auto cfg = core::AxiosConfig::defaults();
    auto svc = core::create_runtime_service(cfg);
    ASSERT_NE(svc, nullptr);

    Dashboard dash(*svc);
    const auto st = dash.collect_state();
    EXPECT_FALSE(st.version_banner.empty());
    EXPECT_TRUE(st.has_hardware);
    EXPECT_GT(st.hardware.cpu.logical_cores, 0U);
    EXPECT_GT(st.hardware.memory.total_bytes, 0U);
    EXPECT_EQ(st.inference_status, inference::ExecutionStatus::Idle);
}

TEST(RuntimeServiceTest, ManagesMemoryAndConfigCleanly) {
    auto cfg = core::AxiosConfig::defaults();
    auto svc = core::create_runtime_service(cfg);

    auto updated = svc->config();
    updated.inference.default_context_length = 2048;
    EXPECT_TRUE(svc->update_config(updated).ok());
    EXPECT_EQ(svc->config().inference.default_context_length, 2048U);

    auto mem_rep = svc->memory_report();
    ASSERT_TRUE(mem_rep.ok());
    EXPECT_GT(mem_rep.value().budget.physical_ram_bytes, 0U);
}

TEST(ThemeTest, BuiltinThemesCycleCleanly) {
    const auto& themes = builtin_themes();
    EXPECT_EQ(themes.size(), 5U);
    EXPECT_EQ(get_theme(0).name, "Cyberpunk");
    EXPECT_EQ(get_theme(5).name, "Cyberpunk");
    EXPECT_NE(get_theme(0).banner_bg, get_theme(1).banner_bg);
}

}  // namespace axios::terminal::testing
