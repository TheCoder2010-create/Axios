#include "axios/core/cli.hpp"
#include "axios/core/config.hpp"
#include "axios/core/logging.hpp"
#include "axios/core/runtime.hpp"
#include "axios/core/version.hpp"
#include "axios/hardware/hardware_monitor.hpp"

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
        << "Commands (Phase 1-2):\n"
        << "  init                     Initialize AXIOS config and workspace directories\n"
        << "  config [show|validate]   Show or validate active configuration\n"
        << "  version                  Show version and build information\n"
        << "  doctor                   Run runtime and configuration diagnostics\n"
        << "  hardware [gpu|memory]    Report real CPU, RAM, disk, and GPU hardware info\n"
        << "  status                   Show runtime and hardware status summary\n"
        << "  help                     Show this help message\n\n"
        << "Examples:\n"
        << "  axios version\n"
        << "  axios init\n"
        << "  axios hardware\n"
        << "  axios hardware gpu\n"
        << "  axios doctor --verbose\n";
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

    if (opts.command == "models" ||
        opts.command == "run" || opts.command == "chat" || opts.command == "sessions" ||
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
