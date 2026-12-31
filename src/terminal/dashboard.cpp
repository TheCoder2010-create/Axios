#include "axios/terminal/dashboard.hpp"
#include "axios/core/version.hpp"
#include "axios/inference/inference_backend.hpp"
#include "axios/models/model_manager.hpp"
#include "axios/scheduler/scheduler.hpp"
#include "axios/storage/memory_store.hpp"

#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>

#include <atomic>
#include <chrono>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <thread>

namespace axios::terminal {

namespace {

std::string fmt_mib(std::uint64_t bytes) {
    std::ostringstream oss;
    oss << (bytes / (1024ULL * 1024ULL)) << " MiB";
    return oss.str();
}

ftxui::Color pressure_color(memory::MemoryPressureLevel lvl) {
    switch (lvl) {
        case memory::MemoryPressureLevel::Normal:
            return ftxui::Color::Green;
        case memory::MemoryPressureLevel::Elevated:
            return ftxui::Color::Yellow;
        case memory::MemoryPressureLevel::High:
            return ftxui::Color::RedLight;
        case memory::MemoryPressureLevel::Critical:
            return ftxui::Color::Red;
    }
    return ftxui::Color::White;
}

}  // namespace

Dashboard::Dashboard(core::AxiosConfig config) : config_(std::move(config)) {}

DashboardState Dashboard::collect_state() const {
    DashboardState st;
    st.version_banner = core::get_version_info().format();

    hardware::HardwareMonitor hw;
    if (auto snap = hw.snapshot(config_.runtime.data_dir); snap.ok()) {
        st.hardware = snap.value();
        st.has_hardware = true;

        memory::MemoryManager mem_mgr(config_.memory);
        st.memory_report = mem_mgr.build_report(st.hardware);

        auto backend = inference::create_llama_backend();
        const auto reg_path = std::filesystem::path(config_.runtime.data_dir) / "models.json";
        models::ModelManager model_mgr(reg_path, config_.inference, mem_mgr, hw, *backend);
        if (model_mgr.load_registry().ok()) {
            st.models = model_mgr.list_models();
        }
    }

    storage::MemoryStore store(config_.storage.database_path);
    if (store.initialize().ok()) {
        if (auto list = store.list_memories("", 10000); list.ok()) {
            st.stored_memories_count = list.value().size();
        }
    }

    return st;
}

int Dashboard::run() {
    using namespace ftxui;

    auto screen = ScreenInteractive::Fullscreen();

    std::mutex state_mutex;
    DashboardState current = collect_state();
    std::atomic<bool> running{true};
    std::atomic<bool> force_refresh{false};

    std::thread poller([&]() {
        while (running.load()) {
            for (int i = 0; i < 10 && running.load() && !force_refresh.load(); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            if (!running.load()) break;
            force_refresh.store(false);
            DashboardState next = collect_state();
            {
                std::lock_guard<std::mutex> lock(state_mutex);
                current = std::move(next);
            }
            screen.PostEvent(Event::Custom);
        }
    });

    auto renderer = Renderer([&]() -> Element {
        DashboardState st;
        {
            std::lock_guard<std::mutex> lock(state_mutex);
            st = current;
        }

        auto header = hbox({
            text(" AXIOS ") | bold | bgcolor(Color::Blue) | color(Color::White),
            text(" " + st.version_banner + " ") | flex,
            text(" [r] Refresh  [q] Quit ") | dim,
        }) | border;

        Elements hw_lines;
        if (st.has_hardware) {
            hw_lines.push_back(text("OS:   " + st.hardware.os_name));
            hw_lines.push_back(text("CPU:  " + st.hardware.cpu.model_name + " (" +
                                    std::to_string(st.hardware.cpu.logical_cores) + " cores)"));
            if (st.hardware.cpu.utilization_percent.has_value()) {
                const float cpu_frac = static_cast<float>(*st.hardware.cpu.utilization_percent / 100.0);
                std::ostringstream cpu_pct;
                cpu_pct << std::fixed << std::setprecision(1) << *st.hardware.cpu.utilization_percent << "%";
                hw_lines.push_back(hbox({
                    text("CPU Util:  "),
                    gauge(cpu_frac) | flex | color(Color::Cyan),
                    text(" " + cpu_pct.str()),
                }));
            }

            if (st.hardware.gpu.available && !st.hardware.gpu.devices.empty()) {
                const auto& g = st.hardware.gpu.devices[0];
                hw_lines.push_back(separator());
                hw_lines.push_back(text("GPU:  " + g.name + " (Driver " + st.hardware.gpu.driver_version + ")"));
                const float vram_frac = g.vram_total_bytes > 0
                                            ? static_cast<float>(g.vram_used_bytes) /
                                                  static_cast<float>(g.vram_total_bytes)
                                            : 0.0f;
                hw_lines.push_back(hbox({
                    text("VRAM:      "),
                    gauge(vram_frac) | flex | color(Color::Green),
                    text(" " + fmt_mib(g.vram_used_bytes) + " / " + fmt_mib(g.vram_total_bytes)),
                }));
                std::ostringstream gstat;
                if (g.gpu_utilization_percent.has_value()) {
                    gstat << "GPU Util: " << *g.gpu_utilization_percent << "%";
                }
                if (g.temperature_celsius.has_value()) {
                    gstat << " | Temp: " << *g.temperature_celsius << "C";
                }
                if (g.power_usage_watts.has_value()) {
                    gstat << " | Power: " << std::fixed << std::setprecision(1) << *g.power_usage_watts << "W";
                }
                hw_lines.push_back(text(gstat.str()));
            } else {
                hw_lines.push_back(text("GPU:  Unavailable (" + st.hardware.gpu.unavailable_reason + ")") | dim);
            }
        } else {
            hw_lines.push_back(text("Hardware telemetry unavailable") | color(Color::Red));
        }

        auto hw_panel = window(text(" Hardware & Live Metrics ") | bold, vbox(std::move(hw_lines))) | flex;

        const float ram_frac = st.hardware.memory.total_bytes > 0
                                   ? static_cast<float>(st.hardware.memory.used_bytes) /
                                         static_cast<float>(st.hardware.memory.total_bytes)
                                   : 0.0f;
        auto mem_panel = window(
            text(" Memory & Pressure ") | bold,
            vbox({
                hbox({
                    text("RAM:       "),
                    gauge(ram_frac) | flex | color(Color::Yellow),
                    text(" " + fmt_mib(st.hardware.memory.used_bytes) + " / " +
                         fmt_mib(st.hardware.memory.total_bytes)),
                }),
                text("Usable VRAM Budget: " + fmt_mib(st.memory_report.budget.usable_vram_bytes)),
                text("Usable RAM Budget:  " + fmt_mib(st.memory_report.budget.usable_ram_bytes)),
                hbox({
                    text("VRAM Pressure: "),
                    text(memory::pressure_level_to_string(st.memory_report.vram_pressure)) |
                        bold | color(pressure_color(st.memory_report.vram_pressure)),
                    text("   RAM Pressure: "),
                    text(memory::pressure_level_to_string(st.memory_report.ram_pressure)) |
                        bold | color(pressure_color(st.memory_report.ram_pressure)),
                }),
                text("Tracked Allocations: " + std::to_string(st.memory_report.allocations.size())),
            })) | flex;

        Elements model_lines;
        if (st.models.empty()) {
            model_lines.push_back(text("No GGUF models registered.") | dim);
            model_lines.push_back(text("Run: axios models register <path.gguf> [alias]") | dim);
        } else {
            for (const auto& m : st.models) {
                model_lines.push_back(text("• " + m.id +
                                           (m.alias.empty() ? "" : " (" + m.alias + ")") +
                                           " | " + fmt_mib(m.file_size_bytes) +
                                           " | ctx=" + std::to_string(m.default_context_length) +
                                           " | " + models::model_status_to_string(m.status)));
            }
        }
        auto models_panel = window(text(" Models & Sessions ") | bold, vbox(std::move(model_lines))) | flex;

        auto sched_panel = window(
            text(" Scheduler & Persistent Memory ") | bold,
            vbox({
                text("Scheduler Mode: Deterministic Rule-Based"),
                text("VRAM Reserve:   " + std::to_string(config_.memory.vram_reserve_mb) + " MiB"),
                text("RAM Reserve:    " + std::to_string(config_.memory.ram_reserve_mb) + " MiB"),
                separator(),
                text("SQLite DB:      " + config_.storage.database_path),
                text("Stored Memories:" + std::string(" ") + std::to_string(st.stored_memories_count)),
            })) | flex;

        return vbox({
            header,
            hbox({hw_panel, mem_panel}) | flex,
            hbox({models_panel, sched_panel}) | flex,
        });
    });

    auto app = CatchEvent(renderer, [&](Event event) {
        if (event == Event::Character('q') || event == Event::Character('Q') ||
            event == Event::Escape) {
            running.store(false);
            screen.ExitLoopClosure()();
            return true;
        }
        if (event == Event::Character('r') || event == Event::Character('R')) {
            force_refresh.store(true);
            return true;
        }
        return false;
    });

    screen.Loop(app);
    running.store(false);
    if (poller.joinable()) {
        poller.join();
    }
    return 0;
}

}  // namespace axios::terminal
