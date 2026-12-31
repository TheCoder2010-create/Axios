#include "axios/core/cli.hpp"
#include "axios/core/config.hpp"
#include "axios/core/logging.hpp"
#include "axios/core/runtime.hpp"
#include "axios/core/version.hpp"
#include "axios/hardware/hardware_monitor.hpp"
#include "axios/inference/inference_backend.hpp"
#include "axios/memory/memory_manager.hpp"
#include "axios/models/model_manager.hpp"
#include "axios/scheduler/scheduler.hpp"

#include <atomic>
#include <filesystem>
#include <iostream>
#include <sstream>

#include <filesystem>
#include <iostream>
#include <sstream>

namespace axios::core {

namespace {

bool is_flag(const std::string& arg) {
    return arg.size() >= 2 && arg[0] == '-';
}

void print_error(const Error& err) {
    std::cerr << "Error: " << err.format() << '\n';
}

int handle_init(const CliOptions& opts) {
    std::error_code ec;
    if (std::filesystem::exists(opts.config_path, ec)) {
        std::cout << "Configuration already exists at: " << opts.config_path.string() << '\n';
    } else {
        auto defaults = AxiosConfig::defaults();
        if (auto s = ConfigLoader::save_to_file(defaults, opts.config_path); !s) {
            print_error(s.error());
            return 1;
        }
        std::cout << "Created default configuration at: " << opts.config_path.string() << '\n';
    }

    auto cfg_res = ConfigLoader::load_from_file(opts.config_path);
    if (!cfg_res) {
        print_error(cfg_res.error());
        return 1;
    }

    Runtime rt;
    if (auto s = rt.initialize(cfg_res.value(), opts.verbose); !s) {
        print_error(s.error());
        return 1;
    }

    std::cout << "Initialized AXIOS workspace directories:\n"
              << "  logs:   " << rt.config().runtime.log_dir << '\n'
              << "  data:   " << rt.config().runtime.data_dir << '\n'
              << "  models: " << rt.config().runtime.models_dir << '\n';
    return 0;
}

int handle_config(const CliOptions& opts, const AxiosConfig& cfg) {
    if (!opts.subcommand.empty() && opts.subcommand != "show" && opts.subcommand != "validate") {
        print_error(Error::make(ErrorCode::InvalidArgument,
                                "Unknown config subcommand: '" + opts.subcommand + "'",
                                "Use 'axios config [show|validate]'"));
        return 1;
    }

    if (opts.subcommand == "validate") {
        if (auto s = ConfigLoader::validate(cfg); !s) {
            print_error(s.error());
            return 1;
        }
        std::cout << "Configuration is valid";
        if (!cfg.loaded_from.empty()) {
            std::cout << " (" << cfg.loaded_from.string() << ")";
        }
        std::cout << ".\n";
        return 0;
    }

    std::cout << ConfigLoader::to_json_string(cfg) << '\n';
    return 0;
}

int handle_doctor(const CliOptions& opts, const AxiosConfig& cfg) {
    const auto ver = get_version_info();
    hardware::HardwareMonitor hw;
    const auto snap = hw.snapshot(cfg.runtime.data_dir);

    std::cout << "AXIOS Doctor\n"
              << "============\n"
              << "Runtime:      " << ver.format() << '\n'
              << "Config file:  "
              << (cfg.loaded_from.empty() ? "(defaults - " + opts.config_path.string() + " not found)"
                                          : cfg.loaded_from.string())
              << '\n'
              << "Config valid: yes\n"
              << "Log file:     " << Logging::log_file_path().string() << '\n'
              << "Directories:  logs=" << cfg.runtime.log_dir
              << ", data=" << cfg.runtime.data_dir
              << ", models=" << cfg.runtime.models_dir << '\n';
    if (snap) {
        std::cout << "CPU:          " << snap.value().cpu.model_name
                  << " (" << snap.value().cpu.logical_cores << " cores)\n"
                  << "GPU (NVML):   "
                  << (snap.value().gpu.available
                          ? (snap.value().gpu.devices.empty() ? "available" : snap.value().gpu.devices[0].name)
                          : "unavailable (" + snap.value().gpu.unavailable_reason + ")")
                  << '\n';
    }
    return 0;
}

int handle_hardware(const CliOptions& opts, const AxiosConfig& cfg) {
    hardware::HardwareMonitor hw;
    if (opts.subcommand.empty()) {
        auto snap = hw.snapshot(cfg.runtime.data_dir);
        if (!snap) {
            print_error(snap.error());
            return 1;
        }
        std::cout << hardware::HardwareMonitor::format_summary(snap.value());
        return 0;
    }
    if (opts.subcommand == "gpu") {
        auto gpu = hw.query_gpu();
        std::cout << hardware::HardwareMonitor::format_gpu(gpu);
        return 0;
    }
    if (opts.subcommand == "memory") {
        auto snap = hw.snapshot(cfg.runtime.data_dir);
        if (!snap) {
            print_error(snap.error());
            return 1;
        }
        std::cout << hardware::HardwareMonitor::format_memory(snap.value());
        return 0;
    }

    print_error(Error::make(ErrorCode::InvalidArgument,
                            "Unknown hardware subcommand: '" + opts.subcommand + "'",
                            "Use 'axios hardware [gpu|memory]'"));
    return 1;
}

int handle_status(const AxiosConfig& cfg) {
    const auto ver = get_version_info();
    hardware::HardwareMonitor hw;
    auto snap = hw.snapshot(cfg.runtime.data_dir);
    if (!snap) {
        print_error(snap.error());
        return 1;
    }

    std::cout << ver.format() << "\n\n"
              << hardware::HardwareMonitor::format_summary(snap.value());
    return 0;
}

inference::ModelLoadParams build_load_params(const CliOptions& opts, const AxiosConfig& cfg,
                                             const std::string& model_path) {
    inference::ModelLoadParams lp;
    lp.model_path = model_path;
    lp.context_length = opts.context_length.value_or(cfg.inference.default_context_length);
    lp.batch_size = opts.batch_size.value_or(cfg.inference.default_batch_size);
    lp.threads = opts.threads.value_or(cfg.inference.default_threads);
    lp.prefer_gpu = opts.cpu_only ? false : cfg.inference.prefer_gpu;
    if (opts.cpu_only) {
        lp.n_gpu_layers = 0;
    } else if (opts.gpu_layers.has_value()) {
        lp.n_gpu_layers = *opts.gpu_layers;
    } else {
        lp.n_gpu_layers = -1;
    }
    return lp;
}

int handle_run(const CliOptions& opts, const AxiosConfig& cfg) {
    if (opts.subcommand.empty()) {
        print_error(Error::make(ErrorCode::InvalidArgument,
                                "Missing GGUF model path",
                                "Usage: axios run <model.gguf> --prompt \"...\""));
        return 1;
    }

    auto backend = inference::create_llama_backend();
    if (auto s = backend->initialize(); !s) {
        print_error(s.error());
        return 1;
    }

    const auto lp = build_load_params(opts, cfg, opts.subcommand);
    if (auto s = backend->load_model(lp); !s) {
        print_error(s.error());
        return 1;
    }

    const std::string prompt = opts.prompt.value_or("Hello! Briefly introduce yourself.");
    inference::GenerationParams gp;
    gp.prompt = prompt;
    gp.max_tokens = opts.max_tokens.value_or(256);
    gp.temperature = opts.temperature.value_or(0.7f);
    gp.on_token = [](const std::string& piece) {
        std::cout << piece << std::flush;
        return true;
    };

    std::atomic<bool> cancel{false};
    auto gen_res = backend->generate(gp, cancel);
    std::cout << '\n';

    if (!gen_res) {
        print_error(gen_res.error());
        return 1;
    }

    const auto& r = gen_res.value();
    std::cout << "\n[stats] backend=" << backend->name()
              << " | gpu_layers=" << backend->active_gpu_layers()
              << " | prompt_tokens=" << r.prompt_tokens
              << " | generated=" << r.generated_tokens
              << " | speed=" << r.tokens_per_second << " tok/s"
              << " | stop=" << r.stop_reason << '\n';

    (void)backend->unload_model();
    backend->shutdown();
    return 0;
}

int handle_models(const CliOptions& opts, const AxiosConfig& cfg) {
    hardware::HardwareMonitor hw;
    memory::MemoryManager mem_mgr(cfg.memory);
    auto backend = inference::create_llama_backend();
    const auto registry_path = std::filesystem::path(cfg.runtime.data_dir) / "models.json";
    models::ModelManager mgr(registry_path, cfg.inference, mem_mgr, hw, *backend);
    if (auto s = mgr.load_registry(); !s) {
        print_error(s.error());
        return 1;
    }

    if (opts.subcommand.empty() || opts.subcommand == "list") {
        (void)mgr.discover_models(cfg.runtime.models_dir);
        const auto list = mgr.list_models();
        if (list.empty()) {
            std::cout << "No models registered. Use 'axios models register <path.gguf> [alias]'.\n";
            return 0;
        }
        std::cout << "Registered Models (" << list.size() << "):\n";
        for (const auto& m : list) {
            std::cout << "  - " << m.id;
            if (!m.alias.empty()) std::cout << " (alias: " << m.alias << ")";
            std::cout << " | " << (m.file_size_bytes / (1024ULL * 1024ULL)) << " MiB"
                      << " | ctx=" << m.default_context_length
                      << " | status=" << models::model_status_to_string(m.status)
                      << " | path=" << m.path << '\n';
        }
        return 0;
    }

    if (opts.subcommand == "register") {
        if (opts.args.empty()) {
            print_error(Error::make(ErrorCode::InvalidArgument,
                                    "Missing model path",
                                    "Usage: axios models register <path.gguf> [alias]"));
            return 1;
        }
        const std::string alias = opts.args.size() >= 2 ? opts.args[1] : "";
        auto res = mgr.register_model(opts.args[0], alias);
        if (!res) {
            print_error(res.error());
            return 1;
        }
        std::cout << "Registered model '" << res.value().id << "'";
        if (!res.value().alias.empty()) {
            std::cout << " with alias '" << res.value().alias << "'";
        }
        std::cout << ".\n";
        return 0;
    }

    if (opts.subcommand == "inspect") {
        if (opts.args.empty()) {
            print_error(Error::make(ErrorCode::InvalidArgument,
                                    "Missing model id or alias",
                                    "Usage: axios models inspect <model>"));
            return 1;
        }
        auto found = mgr.find_model(opts.args[0]);
        if (!found) {
            print_error(found.error());
            return 1;
        }
        auto est = mgr.inspect_model(opts.args[0]);
        if (!est) {
            print_error(est.error());
            return 1;
        }
        const auto& m = found.value();
        std::cout << "Model: " << m.id << (m.alias.empty() ? "" : " (" + m.alias + ")") << '\n'
                  << "Path:  " << m.path << '\n'
                  << "Size:  " << (m.file_size_bytes / (1024ULL * 1024ULL)) << " MiB\n"
                  << memory::MemoryManager::format_estimate(est.value());
        return 0;
    }

    if (opts.subcommand == "load" || opts.subcommand == "switch") {
        if (opts.args.empty()) {
            print_error(Error::make(ErrorCode::InvalidArgument,
                                    "Missing model id or alias",
                                    "Usage: axios models " + opts.subcommand + " <model>"));
            return 1;
        }
        models::LoadModelOptions lopts;
        lopts.context_length = opts.context_length;
        lopts.gpu_layers = opts.gpu_layers;
        lopts.batch_size = opts.batch_size;
        lopts.threads = opts.threads;
        lopts.force_cpu = opts.cpu_only;

        auto s = opts.subcommand == "switch" ? mgr.switch_model(opts.args[0], lopts)
                                             : mgr.load_model(opts.args[0], lopts);
        if (!s) {
            print_error(s.error());
            return 1;
        }
        std::cout << "Model '" << opts.args[0] << "' loaded successfully (gpu_layers="
                  << backend->active_gpu_layers() << ").\n";
        (void)mgr.unload_model();
        backend->shutdown();
        return 0;
    }

    if (opts.subcommand == "unload") {
        std::cout << "No persistent daemon running; stateless CLI models are unloaded on exit.\n";
        return 0;
    }

    print_error(Error::make(ErrorCode::InvalidArgument,
                            "Unknown models subcommand: '" + opts.subcommand + "'",
                            "Use: list, register, inspect, load, unload, switch"));
    return 1;
}

int handle_memory_status(const AxiosConfig& cfg) {
    hardware::HardwareMonitor hw;
    auto snap = hw.snapshot(cfg.runtime.data_dir);
    if (!snap) {
        print_error(snap.error());
        return 1;
    }
    memory::MemoryManager mem_mgr(cfg.memory);
    const auto rep = mem_mgr.build_report(snap.value());
    std::cout << memory::MemoryManager::format_report(rep);
    return 0;
}

int handle_scheduler(const CliOptions& opts, const AxiosConfig& cfg) {
    hardware::HardwareMonitor hw;
    auto snap = hw.snapshot(cfg.runtime.data_dir);
    if (!snap) {
        print_error(snap.error());
        return 1;
    }

    memory::MemoryManager mem_mgr(cfg.memory);
    scheduler::ResourceScheduler sched(cfg.inference, mem_mgr);

    if (opts.subcommand.empty() || opts.subcommand == "status") {
        const auto budget = mem_mgr.compute_budget(snap.value());
        std::cout << "AXIOS Scheduler Status\n"
                  << "======================\n"
                  << "Mode:             Deterministic Rule-Based\n"
                  << "Usable VRAM:      " << (budget.usable_vram_bytes / (1024ULL * 1024ULL)) << " MiB\n"
                  << "Usable RAM:       " << (budget.usable_ram_bytes / (1024ULL * 1024ULL)) << " MiB\n"
                  << "VRAM Pressure:    "
                  << memory::pressure_level_to_string(memory::MemoryManager::detect_vram_pressure(snap.value()))
                  << '\n'
                  << "RAM Pressure:     "
                  << memory::pressure_level_to_string(memory::MemoryManager::detect_ram_pressure(snap.value()))
                  << '\n';
        return 0;
    }

    if (opts.subcommand == "recommend" || opts.subcommand == "explain") {
        if (opts.args.empty() && opts.subcommand == "recommend") {
            print_error(Error::make(ErrorCode::InvalidArgument,
                                    "Missing model id, alias, or GGUF path",
                                    "Usage: axios scheduler recommend <model>"));
            return 1;
        }

        const std::string target = opts.args.empty() ? "" : opts.args[0];
        if (target.empty()) {
            std::cout << "AXIOS Scheduler Policy\n"
                      << "  1. Reserve " << cfg.memory.vram_reserve_mb << " MiB VRAM and "
                      << cfg.memory.ram_reserve_mb << " MiB System RAM.\n"
                      << "  2. Prefer full GPU placement when weights + KV cache + overhead fit.\n"
                      << "  3. Fall back to partial CPU/GPU layer offloading when VRAM is insufficient.\n"
                      << "  4. Evict oldest idle model before rejecting; reject unsafe overcommitment.\n";
            return 0;
        }

        auto backend = inference::create_llama_backend();
        const auto reg_path = std::filesystem::path(cfg.runtime.data_dir) / "models.json";
        models::ModelManager mgr(reg_path, cfg.inference, mem_mgr, hw, *backend);
        (void)mgr.load_registry();

        scheduler::ScheduleRequest req;
        req.model_id = target;
        if (auto found = mgr.find_model(target); found.ok()) {
            req.memory_request.file_size_bytes = found.value().file_size_bytes;
            req.memory_request.context_length =
                opts.context_length.value_or(found.value().default_context_length);
            req.memory_request.requested_gpu_layers =
                opts.gpu_layers.value_or(found.value().default_gpu_layers);
            req.memory_request.prefer_gpu = !opts.cpu_only && found.value().prefer_gpu;
        } else {
            std::error_code ec;
            const std::filesystem::path p(target);
            if (!std::filesystem::exists(p, ec)) {
                print_error(Error::make(ErrorCode::NotFound,
                                        "Model not found in registry or filesystem: " + target));
                return 1;
            }
            req.memory_request.file_size_bytes =
                static_cast<std::uint64_t>(std::filesystem::file_size(p, ec));
            req.memory_request.context_length =
                opts.context_length.value_or(cfg.inference.default_context_length);
            req.memory_request.requested_gpu_layers = opts.gpu_layers.value_or(-1);
            req.memory_request.prefer_gpu = !opts.cpu_only && cfg.inference.prefer_gpu;
        }

        const auto decision = sched.schedule(req, snap.value());
        std::cout << scheduler::ResourceScheduler::format_decision(decision);
        return 0;
    }

    print_error(Error::make(ErrorCode::InvalidArgument,
                            "Unknown scheduler subcommand: '" + opts.subcommand + "'",
                            "Use: status, recommend <model>, explain [model]"));
    return 1;
}

int handle_chat(const CliOptions& opts, const AxiosConfig& cfg) {
    if (opts.subcommand.empty()) {
        print_error(Error::make(ErrorCode::InvalidArgument,
                                "Missing GGUF model path",
                                "Usage: axios chat <model.gguf>"));
        return 1;
    }

    auto backend = inference::create_llama_backend();
    if (auto s = backend->initialize(); !s) {
        print_error(s.error());
        return 1;
    }

    const auto lp = build_load_params(opts, cfg, opts.subcommand);
    if (auto s = backend->load_model(lp); !s) {
        print_error(s.error());
        return 1;
    }

    std::cout << "AXIOS Chat (" << backend->name() << ", gpu_layers=" << backend->active_gpu_layers()
              << "). Type '/exit' to quit.\n";

    std::string line;
    while (true) {
        std::cout << "\n> " << std::flush;
        if (!std::getline(std::cin, line)) {
            break;
        }
        if (line == "/exit" || line == "/quit") {
            break;
        }
        if (line.empty()) {
            continue;
        }

        inference::GenerationParams gp;
        gp.prompt = line;
        gp.max_tokens = opts.max_tokens.value_or(256);
        gp.temperature = opts.temperature.value_or(0.7f);
        gp.on_token = [](const std::string& piece) {
            std::cout << piece << std::flush;
            return true;
        };

        std::atomic<bool> cancel{false};
        auto res = backend->generate(gp, cancel);
        std::cout << '\n';
        if (!res) {
            print_error(res.error());
        } else {
            std::cout << "[" << res.value().generated_tokens << " tokens, "
                      << res.value().tokens_per_second << " tok/s]\n";
        }
    }

    (void)backend->unload_model();
    backend->shutdown();
    return 0;
}

int handle_models(const CliOptions& opts, const AxiosConfig& cfg) {
    hardware::HardwareMonitor hw;
    memory::MemoryManager mem_mgr(cfg.memory);
    auto backend = inference::create_llama_backend();
    const auto registry_path = std::filesystem::path(cfg.runtime.data_dir) / "models.json";
    models::ModelManager mgr(registry_path, cfg.inference, mem_mgr, hw, *backend);
    if (auto s = mgr.load_registry(); !s) {
        print_error(s.error());
        return 1;
    }

    if (opts.subcommand.empty() || opts.subcommand == "list") {
        (void)mgr.discover_models(cfg.runtime.models_dir);
        const auto list = mgr.list_models();
        if (list.empty()) {
            std::cout << "No models registered. Use 'axios models register <path.gguf> [alias]'.\n";
            return 0;
        }
        std::cout << "Registered Models (" << list.size() << "):\n";
        for (const auto& m : list) {
            std::cout << "  - " << m.id;
            if (!m.alias.empty()) std::cout << " (alias: " << m.alias << ")";
            std::cout << " | " << (m.file_size_bytes / (1024ULL * 1024ULL)) << " MiB"
                      << " | ctx=" << m.default_context_length
                      << " | status=" << models::model_status_to_string(m.status)
                      << " | path=" << m.path << '\n';
        }
        return 0;
    }

    if (opts.subcommand == "register") {
        if (opts.args.empty()) {
            print_error(Error::make(ErrorCode::InvalidArgument,
                                    "Missing model path",
                                    "Usage: axios models register <path.gguf> [alias]"));
            return 1;
        }
        const std::string alias = opts.args.size() >= 2 ? opts.args[1] : "";
        auto res = mgr.register_model(opts.args[0], alias);
        if (!res) {
            print_error(res.error());
            return 1;
        }
        std::cout << "Registered model '" << res.value().id << "'";
        if (!res.value().alias.empty()) {
            std::cout << " with alias '" << res.value().alias << "'";
        }
        std::cout << ".\n";
        return 0;
    }

    if (opts.subcommand == "inspect") {
        if (opts.args.empty()) {
            print_error(Error::make(ErrorCode::InvalidArgument,
                                    "Missing model id or alias",
                                    "Usage: axios models inspect <model>"));
            return 1;
        }
        auto found = mgr.find_model(opts.args[0]);
        if (!found) {
            print_error(found.error());
            return 1;
        }
        auto est = mgr.inspect_model(opts.args[0]);
        if (!est) {
            print_error(est.error());
            return 1;
        }
        const auto& m = found.value();
        std::cout << "Model: " << m.id << (m.alias.empty() ? "" : " (" + m.alias + ")") << '\n'
                  << "Path:  " << m.path << '\n'
                  << "Size:  " << (m.file_size_bytes / (1024ULL * 1024ULL)) << " MiB\n"
                  << memory::MemoryManager::format_estimate(est.value());
        return 0;
    }

    if (opts.subcommand == "load" || opts.subcommand == "switch") {
        if (opts.args.empty()) {
            print_error(Error::make(ErrorCode::InvalidArgument,
                                    "Missing model id or alias",
                                    "Usage: axios models " + opts.subcommand + " <model>"));
            return 1;
        }
        models::LoadModelOptions lopts;
        lopts.context_length = opts.context_length;
        lopts.gpu_layers = opts.gpu_layers;
        lopts.batch_size = opts.batch_size;
        lopts.threads = opts.threads;
        lopts.force_cpu = opts.cpu_only;

        auto s = opts.subcommand == "switch" ? mgr.switch_model(opts.args[0], lopts)
                                             : mgr.load_model(opts.args[0], lopts);
        if (!s) {
            print_error(s.error());
            return 1;
        }
        std::cout << "Model '" << opts.args[0] << "' loaded successfully (gpu_layers="
                  << backend->active_gpu_layers() << ").\n";
        (void)mgr.unload_model();
        backend->shutdown();
        return 0;
    }

    if (opts.subcommand == "unload") {
        std::cout << "No persistent daemon running; stateless CLI models are unloaded on exit.\n";
        return 0;
    }

    print_error(Error::make(ErrorCode::InvalidArgument,
                            "Unknown models subcommand: '" + opts.subcommand + "'",
                            "Use: list, register, inspect, load, unload, switch"));
    return 1;
}

int handle_memory_status(const AxiosConfig& cfg) {
    hardware::HardwareMonitor hw;
    auto snap = hw.snapshot(cfg.runtime.data_dir);
    if (!snap) {
        print_error(snap.error());
        return 1;
    }
    memory::MemoryManager mem_mgr(cfg.memory);
    const auto rep = mem_mgr.build_report(snap.value());
    std::cout << memory::MemoryManager::format_report(rep);
    return 0;
}

int handle_scheduler(const CliOptions& opts, const AxiosConfig& cfg) {
    hardware::HardwareMonitor hw;
    auto snap = hw.snapshot(cfg.runtime.data_dir);
    if (!snap) {
        print_error(snap.error());
        return 1;
    }

    memory::MemoryManager mem_mgr(cfg.memory);
    scheduler::ResourceScheduler sched(cfg.inference, mem_mgr);

    if (opts.subcommand.empty() || opts.subcommand == "status") {
        const auto budget = mem_mgr.compute_budget(snap.value());
        std::cout << "AXIOS Scheduler Status\n"
                  << "======================\n"
                  << "Mode:             Deterministic Rule-Based\n"
                  << "Usable VRAM:      " << (budget.usable_vram_bytes / (1024ULL * 1024ULL)) << " MiB\n"
                  << "Usable RAM:       " << (budget.usable_ram_bytes / (1024ULL * 1024ULL)) << " MiB\n"
                  << "VRAM Pressure:    "
                  << memory::pressure_level_to_string(memory::MemoryManager::detect_vram_pressure(snap.value()))
                  << '\n'
                  << "RAM Pressure:     "
                  << memory::pressure_level_to_string(memory::MemoryManager::detect_ram_pressure(snap.value()))
                  << '\n';
        return 0;
    }

    if (opts.subcommand == "recommend" || opts.subcommand == "explain") {
        if (opts.args.empty() && opts.subcommand == "recommend") {
            print_error(Error::make(ErrorCode::InvalidArgument,
                                    "Missing model id, alias, or GGUF path",
                                    "Usage: axios scheduler recommend <model>"));
            return 1;
        }

        const std::string target = opts.args.empty() ? "" : opts.args[0];
        if (target.empty()) {
            std::cout << "AXIOS Scheduler Policy\n"
                      << "  1. Reserve " << cfg.memory.vram_reserve_mb << " MiB VRAM and "
                      << cfg.memory.ram_reserve_mb << " MiB System RAM.\n"
                      << "  2. Prefer full GPU placement when weights + KV cache + overhead fit.\n"
                      << "  3. Fall back to partial CPU/GPU layer offloading when VRAM is insufficient.\n"
                      << "  4. Evict oldest idle model before rejecting; reject unsafe overcommitment.\n";
            return 0;
        }

        auto backend = inference::create_llama_backend();
        const auto reg_path = std::filesystem::path(cfg.runtime.data_dir) / "models.json";
        models::ModelManager mgr(reg_path, cfg.inference, mem_mgr, hw, *backend);
        (void)mgr.load_registry();

        scheduler::ScheduleRequest req;
        req.model_id = target;
        if (auto found = mgr.find_model(target); found.ok()) {
            req.memory_request.file_size_bytes = found.value().file_size_bytes;
            req.memory_request.context_length =
                opts.context_length.value_or(found.value().default_context_length);
            req.memory_request.requested_gpu_layers =
                opts.gpu_layers.value_or(found.value().default_gpu_layers);
            req.memory_request.prefer_gpu = !opts.cpu_only && found.value().prefer_gpu;
        } else {
            std::error_code ec;
            const std::filesystem::path p(target);
            if (!std::filesystem::exists(p, ec)) {
                print_error(Error::make(ErrorCode::NotFound,
                                        "Model not found in registry or filesystem: " + target));
                return 1;
            }
            req.memory_request.file_size_bytes =
                static_cast<std::uint64_t>(std::filesystem::file_size(p, ec));
            req.memory_request.context_length =
                opts.context_length.value_or(cfg.inference.default_context_length);
            req.memory_request.requested_gpu_layers = opts.gpu_layers.value_or(-1);
            req.memory_request.prefer_gpu = !opts.cpu_only && cfg.inference.prefer_gpu;
        }

        const auto decision = sched.schedule(req, snap.value());
        std::cout << scheduler::ResourceScheduler::format_decision(decision);
        return 0;
    }

    print_error(Error::make(ErrorCode::InvalidArgument,
                            "Unknown scheduler subcommand: '" + opts.subcommand + "'",
                            "Use: status, recommend <model>, explain [model]"));
    return 1;
}

}  // namespace

Result<CliOptions> CliParser::parse(int argc, const char* const* argv) {
    CliOptions opts;
    std::vector<std::string> positional;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i] ? argv[i] : "";

        if (arg == "-h" || arg == "--help") {
            opts.help_requested = true;
            continue;
        }
        if (arg == "-v" || arg == "--version") {
            opts.version_requested = true;
            continue;
        }
        if (arg == "--verbose") {
            opts.verbose = true;
            continue;
        }
        if (arg == "--cpu-only") {
            opts.cpu_only = true;
            continue;
        }
        if (arg == "--prompt" || arg == "-p") {
            if (i + 1 >= argc || !argv[i + 1]) {
                return Error::make(ErrorCode::InvalidArgument, "Missing value for " + arg);
            }
            opts.prompt = argv[++i];
            continue;
        }
        if (arg == "--gpu-layers" || arg == "-ngl") {
            if (i + 1 >= argc || !argv[i + 1]) {
                return Error::make(ErrorCode::InvalidArgument, "Missing value for " + arg);
            }
            try {
                opts.gpu_layers = std::stoi(argv[++i]);
            } catch (...) {
                return Error::make(ErrorCode::InvalidArgument, "Invalid integer for " + arg);
            }
            continue;
        }
        if (arg == "--ctx") {
            if (i + 1 >= argc || !argv[i + 1]) {
                return Error::make(ErrorCode::InvalidArgument, "Missing value for --ctx");
            }
            try {
                opts.context_length = static_cast<std::uint32_t>(std::stoul(argv[++i]));
            } catch (...) {
                return Error::make(ErrorCode::InvalidArgument, "Invalid integer for --ctx");
            }
            continue;
        }
        if (arg == "--batch") {
            if (i + 1 >= argc || !argv[i + 1]) {
                return Error::make(ErrorCode::InvalidArgument, "Missing value for --batch");
            }
            try {
                opts.batch_size = static_cast<std::uint32_t>(std::stoul(argv[++i]));
            } catch (...) {
                return Error::make(ErrorCode::InvalidArgument, "Invalid integer for --batch");
            }
            continue;
        }
        if (arg == "--threads") {
            if (i + 1 >= argc || !argv[i + 1]) {
                return Error::make(ErrorCode::InvalidArgument, "Missing value for --threads");
            }
            try {
                opts.threads = static_cast<std::uint32_t>(std::stoul(argv[++i]));
            } catch (...) {
                return Error::make(ErrorCode::InvalidArgument, "Invalid integer for --threads");
            }
            continue;
        }
        if (arg == "--max-tokens") {
            if (i + 1 >= argc || !argv[i + 1]) {
                return Error::make(ErrorCode::InvalidArgument, "Missing value for --max-tokens");
            }
            try {
                opts.max_tokens = static_cast<std::uint32_t>(std::stoul(argv[++i]));
            } catch (...) {
                return Error::make(ErrorCode::InvalidArgument, "Invalid integer for --max-tokens");
            }
            continue;
        }
        if (arg == "--temp") {
            if (i + 1 >= argc || !argv[i + 1]) {
                return Error::make(ErrorCode::InvalidArgument, "Missing value for --temp");
            }
            try {
                opts.temperature = std::stof(argv[++i]);
            } catch (...) {
                return Error::make(ErrorCode::InvalidArgument, "Invalid float for --temp");
            }
            continue;
        }
        if (arg == "--config" || arg == "-c") {
            if (i + 1 >= argc || !argv[i + 1]) {
                return Error::make(ErrorCode::InvalidArgument,
                                   "Missing value for " + arg,
                                   "Usage: axios --config <path> <command>");
            }
            opts.config_path = argv[++i];
            continue;
        }
        if (arg == "--log-level") {
            if (i + 1 >= argc || !argv[i + 1]) {
                return Error::make(ErrorCode::InvalidArgument,
                                   "Missing value for --log-level",
                                   "Expected: trace, debug, info, warn, error, critical, off");
            }
            const std::string level = argv[++i];
            if (auto parsed = parse_log_level(level); !parsed) {
                return parsed.error();
            }
            opts.log_level_override = level;
            continue;
        }
        if (is_flag(arg)) {
            return Error::make(ErrorCode::InvalidArgument,
                               "Unknown flag: '" + arg + "'",
                               "Run 'axios --help' for usage");
        }

        positional.push_back(arg);
    }

    if (!positional.empty()) {
        opts.command = positional[0];
        if (positional.size() >= 2) {
            opts.subcommand = positional[1];
        }
        for (std::size_t i = 2; i < positional.size(); ++i) {
            opts.args.push_back(positional[i]);
        }
    }

    return opts;
}

std::string CliParser::help_text() {
    std::ostringstream oss;
    oss << "AXIOS — Intelligent AI. Efficient Computing.\n\n"
        << "Usage:\n"
        << "  axios [options] <command> [subcommand] [args...]\n\n"
        << "Global Options:\n"
        << "  -c, --config <path>    Path to config JSON (default: config/axios.json)\n"
        << "      --log-level <lvl>  Override log level (trace|debug|info|warn|error|critical|off)\n"
        << "      --verbose          Mirror logs to stderr\n"
        << "  -v, --version          Print version information\n"
        << "  -h, --help             Show this help message\n\n"
        << "Commands (Phase 1-5):\n"
        << "  init                     Initialize AXIOS config and workspace directories\n"
        << "  config [show|validate]   Show or validate active configuration\n"
        << "  version                  Show version and build information\n"
        << "  doctor                   Run runtime and configuration diagnostics\n"
        << "  hardware [gpu|memory]    Report real CPU, RAM, disk, and GPU hardware info\n"
        << "  status                   Show runtime and hardware status summary\n"
        << "  models <subcommand>      Manage GGUF models (list|register|inspect|load|switch)\n"
        << "  memory status            Show VRAM/RAM budgets, pressure, and allocations\n"
        << "  run <model.gguf>         Load a GGUF model and run single-prompt inference\n"
        << "  chat <model.gguf>        Start an interactive terminal chat session\n"
        << "  help                     Show this help message\n\n"
        << "Inference Options (run / chat):\n"
        << "  -p, --prompt <text>      Prompt text for 'run'\n"
        << "  -ngl, --gpu-layers <N>   Number of layers to offload to GPU (-1 = all)\n"
        << "  --ctx <N>                Context length\n"
        << "  --max-tokens <N>         Maximum tokens to generate\n"
        << "  --cpu-only               Force CPU execution (0 GPU layers)\n\n"
        << "Examples:\n"
        << "  axios version\n"
        << "  axios hardware\n"
        << "  axios run models/model.gguf --prompt \"Explain RAII in C++\" --ctx 2048\n";
    return oss.str();
}

int CliApp::run(int argc, const char* const* argv) {
    auto parsed = CliParser::parse(argc, argv);
    if (!parsed) {
        print_error(parsed.error());
        return 1;
    }

    const CliOptions& opts = parsed.value();

    if (opts.version_requested || opts.command == "version") {
        std::cout << get_version_info().format() << '\n';
        return 0;
    }

    if (opts.help_requested || opts.command.empty() || opts.command == "help") {
        std::cout << CliParser::help_text();
        return 0;
    }

    if (opts.command == "init") {
        return handle_init(opts);
    }

    auto cfg_res = ConfigLoader::load_or_default(opts.config_path);
    if (!cfg_res) {
        print_error(cfg_res.error());
        return 1;
    }

    AxiosConfig cfg = cfg_res.value();
    if (opts.log_level_override.has_value()) {
        cfg.runtime.log_level = *opts.log_level_override;
    }

    Runtime runtime;
    if (auto s = runtime.initialize(cfg, opts.verbose); !s) {
        print_error(s.error());
        return 1;
    }

    if (opts.command == "config") {
        return handle_config(opts, runtime.config());
    }
    if (opts.command == "doctor") {
        return handle_doctor(opts, runtime.config());
    }
    if (opts.command == "hardware") {
        return handle_hardware(opts, runtime.config());
    }
    if (opts.command == "status") {
        return handle_status(runtime.config());
    }
    if (opts.command == "run") {
        return handle_run(opts, runtime.config());
    }
    if (opts.command == "chat") {
        return handle_chat(opts, runtime.config());
    }
    if (opts.command == "models") {
        return handle_models(opts, runtime.config());
    }
    if (opts.command == "memory" && (opts.subcommand.empty() || opts.subcommand == "status")) {
        return handle_memory_status(runtime.config());
    }
    if (opts.command == "scheduler") {
        return handle_scheduler(opts, runtime.config());
    }

    if (opts.command == "sessions" ||
        opts.command == "memory" || opts.command == "scheduler" || opts.command == "monitor" ||
        opts.command == "benchmark" || opts.command == "logs") {
        print_error(Error::make(ErrorCode::NotImplemented,
                                "Command '" + opts.command + "' is scheduled for a later phase",
                                "Run 'axios --help' to see available commands"));
        return 2;
    }

    print_error(Error::make(ErrorCode::InvalidArgument,
                            "Unknown command: '" + opts.command + "'",
                            "Run 'axios --help' for usage"));
    return 1;
}

}  // namespace axios::core
