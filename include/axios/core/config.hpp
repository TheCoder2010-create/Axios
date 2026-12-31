#pragma once

#include "axios/core/error.hpp"

#include <cstdint>
#include <filesystem>
#include <string>

namespace axios::core {

struct RuntimeConfig {
    std::string log_level = "info";
    std::string log_dir = "logs";
    std::string data_dir = "data";
    std::string models_dir = "models";
};

struct MemoryConfig {
    std::uint64_t max_vram_mb = 5120;
    std::uint64_t vram_reserve_mb = 512;
    std::uint64_t max_ram_mb = 8192;
    std::uint64_t ram_reserve_mb = 2048;
};

struct InferenceConfig {
    std::uint32_t default_context_length = 4096;
    std::uint32_t default_batch_size = 512;
    std::uint32_t default_threads = 6;
    bool prefer_gpu = true;
};

struct StorageConfig {
    std::string database_path = "data/axios.db";
    bool enable_vector_search = true;
};

struct AxiosConfig {
    RuntimeConfig runtime;
    MemoryConfig memory;
    InferenceConfig inference;
    StorageConfig storage;
    std::filesystem::path loaded_from;

    [[nodiscard]] static AxiosConfig defaults();
};

class ConfigLoader {
public:
    [[nodiscard]] static Result<AxiosConfig> load_from_file(const std::filesystem::path& path);
    [[nodiscard]] static Result<AxiosConfig> load_or_default(const std::filesystem::path& path);
    [[nodiscard]] static Status save_to_file(const AxiosConfig& config,
                                             const std::filesystem::path& path);
    [[nodiscard]] static Status validate(const AxiosConfig& config);
    [[nodiscard]] static std::string to_json_string(const AxiosConfig& config);
};

}  // namespace axios::core
