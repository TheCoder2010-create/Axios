#include "axios/terminal/dashboard.hpp"
#include "axios/terminal/theme.hpp"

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

ftxui::Color pressure_color(memory::MemoryPressureLevel lvl, const TuiTheme& theme) {
    switch (lvl) {
        case memory::MemoryPressureLevel::Normal:
            return theme.ok;
        case memory::MemoryPressureLevel::Elevated:
            return theme.warn;
        case memory::MemoryPressureLevel::High:
        case memory::MemoryPressureLevel::Critical:
            return theme.error;
    }
    return theme.title;
}

}  // namespace

Dashboard::Dashboard(core::IRuntimeService& runtime) : runtime_(runtime) {}

DashboardState Dashboard::collect_state() const {
    DashboardState st;
    st.version_banner = runtime_.version_banner();
    st.config = runtime_.config();
    st.active_model_id = runtime_.active_model_id();
    st.inference_status = runtime_.inference_status();
    st.models = runtime_.list_models();
    st.logs = runtime_.recent_logs(60);

    if (auto hw = runtime_.hardware_snapshot(); hw.ok()) {
        st.hardware = hw.value();
        st.has_hardware = true;
    }
    if (auto mem = runtime_.memory_report(); mem.ok()) {
        st.memory_report = mem.value();
    }
    if (auto mems = runtime_.list_memories(30); mems.ok()) {
        st.memories = mems.value();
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

    // Shared interactive state
    int active_tab = 0;
    const std::vector<std::string> tab_names = {
        "1:Dashboard", "2:Models", "3:Chat", "4:Memory", "5:Scheduler", "6:Logs", "7:Settings"
    };

    // Models tab state
    std::string model_path_input;
    std::string model_alias_input;
    std::string model_action_status;
    int selected_model_idx = 0;

    // Chat tab state (non-blocking worker thread)
    std::mutex chat_mutex;
    std::vector<std::string> chat_history = {"System: Select & load a GGUF model in [2:Models], then chat here."};
    std::string chat_input;
    std::atomic<bool> chat_busy{false};
    std::atomic<bool> chat_cancel{false};
    std::thread chat_worker;

    // Memory tab state
    std::string mem_text_input;
    std::string mem_tags_input;
    std::string mem_search_input;
    std::string mem_status_msg;
    std::vector<storage::MemoryRecord> mem_search_results;

    // Scheduler tab state
    std::string sched_model_input;
    std::string sched_result_text = "Enter a registered model ID, alias, or GGUF path to inspect placement.";

    // Settings tab state
    bool prefer_gpu_toggle = current.config.inference.prefer_gpu;
    std::string max_vram_input = std::to_string(current.config.memory.max_vram_mb);
    std::string ctx_len_input = std::to_string(current.config.inference.default_context_length);
    std::string settings_status;

    // Theme state (default: Cyberpunk multi-color)
    int theme_index = 0;
    std::vector<std::string> theme_names;
    for (const auto& t : builtin_themes()) {
        theme_names.push_back(t.name);
    }

    // Background hardware & telemetry poller (non-blocking)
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

    auto trigger_refresh = [&]() { force_refresh.store(true); };

    // --- Tab 2: Models components ---
    auto in_model_path = Input(&model_path_input, "Path to .gguf file");
    auto in_model_alias = Input(&model_alias_input, "Optional alias");
    auto btn_register_model = Button("Register", [&]() {
        auto res = runtime_.register_model(model_path_input, model_alias_input);
        model_action_status = res.ok() ? ("Registered: " + res.value().id)
                                       : ("Error: " + res.error().format());
        if (res.ok()) {
            model_path_input.clear();
            model_alias_input.clear();
        }
        trigger_refresh();
    });
    auto btn_load_model = Button("Load Selected", [&]() {
        DashboardState st;
        {
            std::lock_guard<std::mutex> lock(state_mutex);
            st = current;
        }
        if (st.models.empty() || selected_model_idx < 0 ||
            selected_model_idx >= static_cast<int>(st.models.size())) {
            model_action_status = "No model selected.";
            return;
        }
        const auto& m = st.models[static_cast<std::size_t>(selected_model_idx)];
        auto s = runtime_.load_model(m.id);
        model_action_status = s.ok() ? ("Loaded: " + m.id) : ("Error: " + s.error().format());
        trigger_refresh();
    });
    auto btn_unload_model = Button("Unload Active", [&]() {
        auto s = runtime_.unload_model();
        model_action_status = s.ok() ? "Model unloaded." : ("Error: " + s.error().format());
        trigger_refresh();
    });
    auto models_container = Container::Vertical({
        Container::Horizontal({in_model_path, in_model_alias, btn_register_model}),
        Container::Horizontal({btn_load_model, btn_unload_model}),
    });

    // --- Tab 3: Chat components ---
    auto in_chat = Input(&chat_input, "Type prompt and press Send...");
    auto btn_send_chat = Button("Send", [&]() {
        if (chat_busy.load() || chat_input.empty()) return;
        const std::string prompt = chat_input;
        chat_input.clear();
        {
            std::lock_guard<std::mutex> lock(chat_mutex);
            chat_history.push_back("You: " + prompt);
            chat_history.push_back("AI: ");
        }
        chat_cancel.store(false);
        chat_busy.store(true);
        if (chat_worker.joinable()) chat_worker.join();
        chat_worker = std::thread([&, prompt]() {
            inference::GenerationParams gp;
            gp.prompt = prompt;
            gp.max_tokens = 256;
            gp.on_token = [&](const std::string& piece) {
                std::lock_guard<std::mutex> lock(chat_mutex);
                if (!chat_history.empty()) chat_history.back() += piece;
                screen.PostEvent(Event::Custom);
                return !chat_cancel.load();
            };
            auto res = runtime_.generate(gp, chat_cancel);
            {
                std::lock_guard<std::mutex> lock(chat_mutex);
                if (!res.ok()) {
                    chat_history.push_back("Error: " + res.error().format());
                } else {
                    std::ostringstream stats;
                    stats << "[" << res.value().generated_tokens << " tok, "
                          << std::fixed << std::setprecision(1) << res.value().tokens_per_second << " tok/s]";
                    chat_history.push_back(stats.str());
                }
            }
            chat_busy.store(false);
            screen.PostEvent(Event::Custom);
        });
    });
    auto btn_stop_chat = Button("Stop", [&]() { chat_cancel.store(true); });
    auto chat_container = Container::Horizontal({in_chat, btn_send_chat, btn_stop_chat});

    // --- Tab 4: Memory components ---
    auto in_mem_text = Input(&mem_text_input, "Memory note...");
    auto in_mem_tags = Input(&mem_tags_input, "tags (comma-sep)");
    auto btn_mem_add = Button("Add Memory", [&]() {
        auto res = runtime_.add_memory(mem_text_input, mem_tags_input);
        mem_status_msg = res.ok() ? ("Saved memory #" + std::to_string(res.value()))
                                  : ("Error: " + res.error().format());
        if (res.ok()) {
            mem_text_input.clear();
            mem_tags_input.clear();
        }
        trigger_refresh();
    });
    auto in_mem_search = Input(&mem_search_input, "Semantic search query...");
    auto btn_mem_search = Button("Search", [&]() {
        auto res = runtime_.search_memories(mem_search_input, 10);
        if (res.ok()) {
            mem_search_results = res.value();
            mem_status_msg = "Found " + std::to_string(mem_search_results.size()) + " match(es).";
        } else {
            mem_status_msg = "Error: " + res.error().format();
        }
    });
    auto memory_container = Container::Vertical({
        Container::Horizontal({in_mem_text, in_mem_tags, btn_mem_add}),
        Container::Horizontal({in_mem_search, btn_mem_search}),
    });

    // --- Tab 5: Scheduler components ---
    auto in_sched_model = Input(&sched_model_input, "Model ID, alias, or .gguf path");
    auto btn_sched_eval = Button("Explain Placement", [&]() {
        auto res = runtime_.recommend_schedule(sched_model_input);
        sched_result_text = res.ok() ? scheduler::ResourceScheduler::format_decision(res.value())
                                     : ("Error: " + res.error().format());
    });
    auto sched_container = Container::Horizontal({in_sched_model, btn_sched_eval});

    // --- Tab 7: Settings components ---
    auto chk_gpu = Checkbox("Prefer GPU Offloading", &prefer_gpu_toggle);
    auto in_vram = Input(&max_vram_input, "Max VRAM (MiB)");
    auto in_ctx = Input(&ctx_len_input, "Default Context Length");
    auto btn_save_settings = Button("Apply Settings", [&]() {
        auto cfg = runtime_.config();
        cfg.inference.prefer_gpu = prefer_gpu_toggle;
        try {
            cfg.memory.max_vram_mb = std::stoull(max_vram_input);
            cfg.inference.default_context_length = static_cast<std::uint32_t>(std::stoul(ctx_len_input));
            auto s = runtime_.update_config(cfg);
            settings_status = s.ok() ? "Settings applied." : ("Error: " + s.error().format());
            trigger_refresh();
        } catch (...) {
            settings_status = "Invalid numeric value.";
        }
    });
    auto theme_selector = Toggle(&theme_names, &theme_index);
    auto settings_container = Container::Vertical({theme_selector, chk_gpu, in_vram, in_ctx, btn_save_settings});

    auto tab_menu = Toggle(&tab_names, &active_tab);
    auto tab_content = Container::Tab({
        Container::Vertical({}),  // 0: Dashboard (read-only live view)
        models_container,         // 1: Models
        chat_container,           // 2: Chat
        memory_container,         // 3: Memory
        sched_container,          // 4: Scheduler
        Container::Vertical({}),  // 5: Logs
        settings_container,       // 6: Settings
    }, &active_tab);

    auto root_container = Container::Vertical({tab_menu, tab_content});

    auto renderer = Renderer(root_container, [&]() -> Element {
        DashboardState st;
        {
            std::lock_guard<std::mutex> lock(state_mutex);
            st = current;
        }

        const auto& theme = get_theme(static_cast<std::size_t>(theme_index));

        auto header = vbox({
            hbox({
                text(" AXIOS TUI ") | bold | bgcolor(theme.banner_bg) | color(theme.banner_fg),
                text(" " + st.version_banner + " ") | flex | color(theme.title),
                text(" [" + theme.name + "] ") | bold | color(theme.accent),
                text(" Status: " + inference::execution_status_to_string(st.inference_status) + " ") | bold | color(theme.ok),
                text(" [1-7] Tabs [t] Theme [r] Refresh [q] Quit ") | dim,
            }),
            tab_menu->Render(),
        }) | borderStyled(ROUNDED, theme.border);

        Element body = text("");
        if (active_tab == 0) {
            Elements hw_lines;
            if (st.has_hardware) {
                hw_lines.push_back(text("OS:  " + st.hardware.os_name));
                hw_lines.push_back(text("CPU: " + st.hardware.cpu.model_name + " (" +
                                        std::to_string(st.hardware.cpu.logical_cores) + " cores)"));
                if (st.hardware.cpu.utilization_percent.has_value()) {
                    const float cpu_frac = static_cast<float>(*st.hardware.cpu.utilization_percent / 100.0);
                    std::ostringstream cp;
                    cp << std::fixed << std::setprecision(1) << *st.hardware.cpu.utilization_percent << "%";
                    hw_lines.push_back(hbox({text("CPU: "), gauge(cpu_frac) | flex | color(theme.cpu_gauge), text(" " + cp.str()) | color(theme.accent)}));
                }
                if (st.hardware.gpu.available && !st.hardware.gpu.devices.empty()) {
                    const auto& g = st.hardware.gpu.devices[0];
                    hw_lines.push_back(separator() | color(theme.border));
                    hw_lines.push_back(text("GPU: " + g.name + " (Driver " + st.hardware.gpu.driver_version + ")") | color(theme.title));
                    const float vf = g.vram_total_bytes > 0
                                         ? static_cast<float>(g.vram_used_bytes) / static_cast<float>(g.vram_total_bytes)
                                         : 0.0f;
                    hw_lines.push_back(hbox({text("VRAM:"), gauge(vf) | flex | color(theme.vram_gauge),
                                             text(" " + fmt_mib(g.vram_used_bytes) + "/" + fmt_mib(g.vram_total_bytes)) | color(theme.accent)}));
                    std::ostringstream gs;
                    if (g.gpu_utilization_percent.has_value()) gs << "Util: " << *g.gpu_utilization_percent << "%";
                    if (g.temperature_celsius.has_value()) gs << " | Temp: " << *g.temperature_celsius << "C";
                    if (g.power_usage_watts.has_value()) gs << " | Power: " << std::fixed << std::setprecision(1) << *g.power_usage_watts << "W";
                    hw_lines.push_back(text(gs.str()) | color(theme.ok));
                } else {
                    hw_lines.push_back(text("GPU: Unavailable (" + st.hardware.gpu.unavailable_reason + ")") | dim);
                }
            }
            const float rf = st.hardware.memory.total_bytes > 0
                                 ? static_cast<float>(st.hardware.memory.used_bytes) / static_cast<float>(st.hardware.memory.total_bytes)
                                 : 0.0f;
            auto mem_box = window(text(" Memory & Pressure ") | bold | color(theme.title), vbox({
                hbox({text("RAM: "), gauge(rf) | flex | color(theme.ram_gauge),
                      text(" " + fmt_mib(st.hardware.memory.used_bytes) + "/" + fmt_mib(st.hardware.memory.total_bytes)) | color(theme.accent)}),
                text("Usable VRAM: " + fmt_mib(st.memory_report.budget.usable_vram_bytes) +
                     " | Usable RAM: " + fmt_mib(st.memory_report.budget.usable_ram_bytes)),
                hbox({
                    text("VRAM Pressure: "),
                    text(memory::pressure_level_to_string(st.memory_report.vram_pressure)) | bold | color(pressure_color(st.memory_report.vram_pressure, theme)),
                    text("  RAM Pressure: "),
                    text(memory::pressure_level_to_string(st.memory_report.ram_pressure)) | bold | color(pressure_color(st.memory_report.ram_pressure, theme)),
                }),
                text("Active Model: " + st.active_model_id.value_or("(none)")) | color(theme.accent),
                text("Registered Models: " + std::to_string(st.models.size()) +
                     " | Stored Memories: " + std::to_string(st.memories.size())),
            })) | color(theme.border) | flex;
            body = hbox({window(text(" Hardware ") | bold | color(theme.title), vbox(std::move(hw_lines))) | color(theme.border) | flex, mem_box}) | flex;
        } else if (active_tab == 1) {
            Elements list_els;
            if (st.models.empty()) {
                list_els.push_back(text("No GGUF models registered. Enter a .gguf path above or place files in models/.") | dim);
            } else {
                for (int i = 0; i < static_cast<int>(st.models.size()); ++i) {
                    const auto& m = st.models[static_cast<std::size_t>(i)];
                    auto row = text((i == selected_model_idx ? "> " : "  ") + m.id +
                                    (m.alias.empty() ? "" : " (" + m.alias + ")") +
                                    " | " + fmt_mib(m.file_size_bytes) +
                                    " | " + models::model_status_to_string(m.status));
                    if (i == selected_model_idx) {
                        row = row | bold | bgcolor(theme.highlight_bg) | color(theme.highlight_fg);
                    }
                    list_els.push_back(row);
                }
            }
            body = window(text(" Model Management (Up/Down to select) ") | bold | color(theme.title), vbox({
                hbox({in_model_path->Render() | flex, text(" "), in_model_alias->Render() | size(WIDTH, EQUAL, 20), btn_register_model->Render()}),
                hbox({btn_load_model->Render(), btn_unload_model->Render(), text("  " + model_action_status) | bold | color(theme.accent)}),
                separator() | color(theme.border),
                vbox(std::move(list_els)) | flex,
            })) | color(theme.border) | flex;
        } else if (active_tab == 2) {
            Elements msg_els;
            {
                std::lock_guard<std::mutex> lock(chat_mutex);
                const std::size_t start = chat_history.size() > 20 ? chat_history.size() - 20 : 0;
                for (std::size_t i = start; i < chat_history.size(); ++i) {
                    msg_els.push_back(paragraph(chat_history[i]));
                }
            }
            body = window(text(" Interactive Inference & Chat ") | bold, vbox({
                text("Active Model: " + st.active_model_id.value_or("(none loaded)") +
                     (chat_busy.load() ? " [Generating...]" : "")) | dim,
                separator(),
                vbox(std::move(msg_els)) | flex,
                separator(),
                hbox({in_chat->Render() | flex, btn_send_chat->Render(), btn_stop_chat->Render()}),
            })) | flex;
        } else if (active_tab == 3) {
            Elements mem_els;
            const auto& display_list = mem_search_results.empty() ? st.memories : mem_search_results;
            for (const auto& m : display_list) {
                mem_els.push_back(text("[" + std::to_string(m.id) + "] " + m.content +
                                       (m.tags.empty() ? "" : " [" + m.tags + "]")));
            }
            body = window(text(" Persistent AI Memory (SQLite) ") | bold, vbox({
                hbox({in_mem_text->Render() | flex, text(" "), in_mem_tags->Render() | size(WIDTH, EQUAL, 20), btn_mem_add->Render()}),
                hbox({in_mem_search->Render() | flex, btn_mem_search->Render(), text(" " + mem_status_msg) | bold}),
                separator(),
                vbox(std::move(mem_els)) | flex,
            })) | flex;
        } else if (active_tab == 4) {
            Elements sched_lines;
            std::istringstream iss(sched_result_text);
            std::string l;
            while (std::getline(iss, l)) sched_lines.push_back(text(l));
            body = window(text(" Resource-Aware Scheduler ") | bold, vbox({
                hbox({in_sched_model->Render() | flex, btn_sched_eval->Render()}),
                separator(),
                vbox(std::move(sched_lines)) | flex,
            })) | flex;
        } else if (active_tab == 5) {
            Elements log_els;
            const std::size_t start = st.logs.size() > 25 ? st.logs.size() - 25 : 0;
            for (std::size_t i = start; i < st.logs.size(); ++i) {
                log_els.push_back(text(st.logs[i]));
            }
            body = window(text(" Runtime Logs & Diagnostics ") | bold, vbox(std::move(log_els))) | flex;
        } else if (active_tab == 6) {
            body = window(text(" Runtime Settings & Theme ") | bold | color(theme.title), vbox({
                hbox({text("Color Theme:           "), theme_selector->Render()}),
                separator() | color(theme.border),
                chk_gpu->Render(),
                hbox({text("Max VRAM (MiB):        "), in_vram->Render() | size(WIDTH, EQUAL, 16)}),
                hbox({text("Default Context Len:   "), in_ctx->Render() | size(WIDTH, EQUAL, 16)}),
                hbox({btn_save_settings->Render(), text("  " + settings_status) | bold | color(theme.accent)}),
            })) | color(theme.border) | flex;
        }

        return vbox({header, body});
    });

    auto app = CatchEvent(renderer, [&](Event event) {
        if (event == Event::Character('q') || event == Event::Escape) {
            running.store(false);
            chat_cancel.store(true);
            screen.ExitLoopClosure()();
            return true;
        }
        if (event == Event::Character('t') && active_tab != 2 && active_tab != 3 && active_tab != 4) {
            theme_index = (theme_index + 1) % static_cast<int>(builtin_themes().size());
            return true;
        }
        if (event == Event::Character('r') && active_tab != 2 && active_tab != 3 && active_tab != 4) {
            trigger_refresh();
            return true;
        }
        if (event.is_character() && event.character().size() == 1) {
            const char ch = event.character()[0];
            if (ch >= '1' && ch <= '7' && active_tab != 2) {
                active_tab = ch - '1';
                return true;
            }
        }
        if (active_tab == 1) {
            if (event == Event::ArrowUp && selected_model_idx > 0) {
                --selected_model_idx;
                return true;
            }
            if (event == Event::ArrowDown) {
                ++selected_model_idx;
                return true;
            }
        }
        return false;
    });

    screen.Loop(app);
    running.store(false);
    chat_cancel.store(true);
    if (chat_worker.joinable()) chat_worker.join();
    if (poller.joinable()) poller.join();
    return 0;
}

}  // namespace axios::terminal
