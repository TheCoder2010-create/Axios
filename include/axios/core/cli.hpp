#pragma once

#include "axios/core/error.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace axios::core {

struct CliOptions {
    std::filesystem::path config_path = "config/axios.json";
    std::optional<std::string> log_level_override;
    bool verbose = false;
    bool help_requested = false;
    bool version_requested = false;

    // Inference options (run / chat)
    std::optional<std::string> prompt;
    std::optional<std::int32_t> gpu_layers;
    std::optional<std::uint32_t> context_length;
    std::optional<std::uint32_t> batch_size;
    std::optional<std::uint32_t> threads;
    std::optional<std::uint32_t> max_tokens;
    std::optional<float> temperature;
    bool cpu_only = false;

    std::string command;
    std::string subcommand;
    std::vector<std::string> args;
};

class CliParser {
public:
    [[nodiscard]] static Result<CliOptions> parse(int argc, const char* const* argv);
    [[nodiscard]] static std::string help_text();
};

class CliApp {
public:
    [[nodiscard]] static int run(int argc, const char* const* argv);
};

}  // namespace axios::core
