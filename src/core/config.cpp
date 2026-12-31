#include "axios/core/config.hpp"
#include "axios/core/logging.hpp"

#include <fstream>
#include <nlohmann/json.hpp>

namespace axios::core {

namespace {

template <typename T>
Status read_field(const nlohmann::json& obj, const char* key, T& out) {
    if (!obj.contains(key)) {
        return Status::Ok();
    }
    try {
        out = obj.at(key).get<T>();
        return Status::Ok();
    } catch (const nlohmann::json::exception& ex) {
        return Error::make(ErrorCode::ConfigError,
                           std::string("Invalid type for config field '") + key + "'",
                           ex.what());
    }
}

nlohmann::json to_json(const AxiosConfig& config) {
    return nlohmann::json{
        {"runtime", {
            {"log_level", config.runtime.log_level},
            {"log_dir", config.runtime.log_dir},
            {"data_dir", config.runtime.data_dir},
            {"models_dir", config.runtime.models_dir}
        }},
        {"memory", {
            {"max_vram_mb", config.memory.max_vram_mb},
            {"vram_reserve_mb", config.memory.vram_reserve_mb},
            {"max_ram_mb", config.memory.max_ram_mb},
            {"ram_reserve_mb", config.memory.ram_reserve_mb}
        }},
        {"inference", {
            {"default_context_length", config.inference.default_context_length},
            {"default_batch_size", config.inference.default_batch_size},
            {"default_threads", config.inference.default_threads},
            {"prefer_gpu", config.inference.prefer_gpu}
        }},
        {"storage", {
            {"database_path", config.storage.database_path},
            {"enable_vector_search", config.storage.enable_vector_search}
        }}
    };
}

}  // namespace

AxiosConfig AxiosConfig::defaults() {
    return AxiosConfig{};
}

Result<AxiosConfig> ConfigLoader::load_from_file(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return Error::make(ErrorCode::NotFound,
                           "Configuration file not found: " + path.string());
    }

    std::ifstream file(path);
    if (!file.is_open()) {
        return Error::make(ErrorCode::IoError,
                           "Unable to open configuration file: " + path.string());
    }

    nlohmann::json root;
    try {
        file >> root;
    } catch (const nlohmann::json::parse_error& ex) {
        return Error::make(ErrorCode::ConfigError,
                           "Failed to parse JSON in configuration file: " + path.string(),
                           ex.what());
    }

    if (!root.is_object()) {
        return Error::make(ErrorCode::ConfigError,
                           "Root configuration must be a JSON object",
                           path.string());
    }

    AxiosConfig config = AxiosConfig::defaults();
    config.loaded_from = path;

    if (root.contains("runtime")) {
        const auto& rt = root.at("runtime");
        if (!rt.is_object()) {
            return Error::make(ErrorCode::ConfigError, "'runtime' section must be a JSON object");
        }
        if (auto s = read_field(rt, "log_level", config.runtime.log_level); !s) return s.error();
        if (auto s = read_field(rt, "log_dir", config.runtime.log_dir); !s) return s.error();
        if (auto s = read_field(rt, "data_dir", config.runtime.data_dir); !s) return s.error();
        if (auto s = read_field(rt, "models_dir", config.runtime.models_dir); !s) return s.error();
    }

    if (root.contains("memory")) {
        const auto& mem = root.at("memory");
        if (!mem.is_object()) {
            return Error::make(ErrorCode::ConfigError, "'memory' section must be a JSON object");
        }
        if (auto s = read_field(mem, "max_vram_mb", config.memory.max_vram_mb); !s) return s.error();
        if (auto s = read_field(mem, "vram_reserve_mb", config.memory.vram_reserve_mb); !s) return s.error();
        if (auto s = read_field(mem, "max_ram_mb", config.memory.max_ram_mb); !s) return s.error();
        if (auto s = read_field(mem, "ram_reserve_mb", config.memory.ram_reserve_mb); !s) return s.error();
    }

    if (root.contains("inference")) {
        const auto& inf = root.at("inference");
        if (!inf.is_object()) {
            return Error::make(ErrorCode::ConfigError, "'inference' section must be a JSON object");
        }
        if (auto s = read_field(inf, "default_context_length", config.inference.default_context_length); !s) return s.error();
        if (auto s = read_field(inf, "default_batch_size", config.inference.default_batch_size); !s) return s.error();
        if (auto s = read_field(inf, "default_threads", config.inference.default_threads); !s) return s.error();
        if (auto s = read_field(inf, "prefer_gpu", config.inference.prefer_gpu); !s) return s.error();
    }

    if (root.contains("storage")) {
        const auto& st = root.at("storage");
        if (!st.is_object()) {
            return Error::make(ErrorCode::ConfigError, "'storage' section must be a JSON object");
        }
        if (auto s = read_field(st, "database_path", config.storage.database_path); !s) return s.error();
        if (auto s = read_field(st, "enable_vector_search", config.storage.enable_vector_search); !s) return s.error();
    }

    if (auto valid = validate(config); !valid) {
        return valid.error();
    }

    return config;
}

Result<AxiosConfig> ConfigLoader::load_or_default(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return AxiosConfig::defaults();
    }
    return load_from_file(path);
}

Status ConfigLoader::save_to_file(const AxiosConfig& config, const std::filesystem::path& path) {
    if (auto valid = validate(config); !valid) {
        return valid;
    }

    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            return Error::make(ErrorCode::IoError,
                               "Failed to create parent directory for config: " + path.string(),
                               ec.message());
        }
    }

    std::ofstream file(path, std::ios::trunc);
    if (!file.is_open()) {
        return Error::make(ErrorCode::IoError,
                           "Unable to write configuration file: " + path.string());
    }

    file << to_json(config).dump(2) << '\n';
    if (!file.good()) {
        return Error::make(ErrorCode::IoError,
                           "Error writing configuration file: " + path.string());
    }

    return Status::Ok();
}

Status ConfigLoader::validate(const AxiosConfig& config) {
    if (auto lvl = parse_log_level(config.runtime.log_level); !lvl) {
        return lvl.error();
    }
    if (config.runtime.log_dir.empty() || config.runtime.data_dir.empty() ||
        config.runtime.models_dir.empty()) {
        return Error::make(ErrorCode::ConfigError,
                           "Runtime directories (log_dir, data_dir, models_dir) must not be empty");
    }
    if (config.storage.database_path.empty()) {
        return Error::make(ErrorCode::ConfigError, "storage.database_path must not be empty");
    }
    if (config.inference.default_context_length == 0 || config.inference.default_batch_size == 0 ||
        config.inference.default_threads == 0) {
        return Error::make(ErrorCode::ConfigError,
                           "Inference context_length, batch_size, and threads must be greater than 0");
    }
    if (config.memory.max_ram_mb == 0) {
        return Error::make(ErrorCode::ConfigError, "memory.max_ram_mb must be greater than 0");
    }
    if (config.memory.vram_reserve_mb >= config.memory.max_vram_mb && config.memory.max_vram_mb > 0) {
        return Error::make(ErrorCode::ConfigError,
                           "memory.vram_reserve_mb must be less than memory.max_vram_mb");
    }
    if (config.memory.ram_reserve_mb >= config.memory.max_ram_mb) {
        return Error::make(ErrorCode::ConfigError,
                           "memory.ram_reserve_mb must be less than memory.max_ram_mb");
    }
    return Status::Ok();
}

std::string ConfigLoader::to_json_string(const AxiosConfig& config) {
    return to_json(config).dump(2);
}

}  // namespace axios::core
