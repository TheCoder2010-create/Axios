#include "axios/core/runtime_api.hpp"
#include "axios/core/logging.hpp"
#include "axios/core/version.hpp"
#include "axios/hardware/hardware_monitor.hpp"
#include "axios/inference/inference_backend.hpp"
#include "axios/memory/memory_manager.hpp"
#include "axios/models/model_manager.hpp"

#include <filesystem>
#include <fstream>
#include <mutex>

namespace axios::core {

namespace {

class AxiosRuntimeService final : public IRuntimeService {
public:
    explicit AxiosRuntimeService(AxiosConfig config)
        : config_(std::move(config)),
          mem_mgr_(config_.memory),
          backend_(inference::create_llama_backend()),
          model_mgr_(std::filesystem::path(config_.runtime.data_dir) / "models.json",
                     config_.inference, mem_mgr_, hw_, *backend_),
          scheduler_(config_.inference, mem_mgr_),
          store_(config_.storage.database_path) {
        (void)model_mgr_.load_registry();
        (void)store_.initialize();
        if (backend_) {
            (void)backend_->initialize();
        }
    }

    ~AxiosRuntimeService() override {
        if (backend_) {
            (void)backend_->unload_model();
            backend_->shutdown();
        }
        store_.close();
    }

    std::string version_banner() const override {
        return get_version_info().format();
    }

    AxiosConfig config() const override {
        std::lock_guard<std::mutex> lock(cfg_mutex_);
        return config_;
    }

    Status update_config(const AxiosConfig& new_config) override {
        if (auto s = ConfigLoader::validate(new_config); !s) {
            return s;
        }
        {
            std::lock_guard<std::mutex> lock(cfg_mutex_);
            config_ = new_config;
        }
        mem_mgr_.update_config(new_config.memory);
        if (!new_config.loaded_from.empty()) {
            (void)ConfigLoader::save_to_file(new_config, new_config.loaded_from);
        }
        return Status::Ok();
    }

    Result<hardware::HardwareSnapshot> hardware_snapshot() const override {
        return hw_.snapshot(config().runtime.data_dir);
    }

    Result<memory::MemoryReport> memory_report() const override {
        auto snap = hardware_snapshot();
        if (!snap) return snap.error();
        return mem_mgr_.build_report(snap.value());
    }

    std::vector<models::ModelEntry> list_models() override {
        (void)model_mgr_.discover_models(config().runtime.models_dir);
        return model_mgr_.list_models();
    }

    Result<models::ModelEntry> register_model(const std::string& path,
                                              const std::string& alias) override {
        return model_mgr_.register_model(path, alias);
    }

    Status load_model(const std::string& id_or_alias,
                      const models::LoadModelOptions& opts) override {
        return model_mgr_.switch_model(id_or_alias, opts);
    }

    Status unload_model() override {
        return model_mgr_.unload_model();
    }

    std::optional<std::string> active_model_id() const override {
        return model_mgr_.active_model_id();
    }

    inference::ExecutionStatus inference_status() const override {
        return backend_ ? backend_->status() : inference::ExecutionStatus::Uninitialized;
    }

    Result<inference::GenerationResult> generate(const inference::GenerationParams& params,
                                               std::atomic<bool>& cancel_flag) override {
        if (!backend_) {
            return Error::make(ErrorCode::BackendError, "Inference backend unavailable");
        }
        return backend_->generate(params, cancel_flag);
    }

    Result<scheduler::ScheduleDecision> recommend_schedule(
        const std::string& id_or_alias_or_path,
        std::optional<std::uint32_t> context_length) override {
        auto snap = hardware_snapshot();
        if (!snap) return snap.error();

        const auto cfg = config();
        scheduler::ScheduleRequest req;
        req.model_id = id_or_alias_or_path;
        if (auto found = model_mgr_.find_model(id_or_alias_or_path); found.ok()) {
            req.memory_request.file_size_bytes = found.value().file_size_bytes;
            req.memory_request.context_length =
                context_length.value_or(found.value().default_context_length);
            req.memory_request.requested_gpu_layers = found.value().default_gpu_layers;
            req.memory_request.prefer_gpu = found.value().prefer_gpu;
        } else {
            std::error_code ec;
            const std::filesystem::path p(id_or_alias_or_path);
            if (!std::filesystem::exists(p, ec)) {
                return Error::make(ErrorCode::NotFound,
                                   "Model not found: " + id_or_alias_or_path);
            }
            req.memory_request.file_size_bytes =
                static_cast<std::uint64_t>(std::filesystem::file_size(p, ec));
            req.memory_request.context_length =
                context_length.value_or(cfg.inference.default_context_length);
            req.memory_request.requested_gpu_layers = -1;
            req.memory_request.prefer_gpu = cfg.inference.prefer_gpu;
        }
        return scheduler_.schedule(req, snap.value());
    }

    Result<std::int64_t> add_memory(const std::string& content,
                                    const std::string& tags) override {
        return store_.add_memory(content, tags);
    }

    Result<std::vector<storage::MemoryRecord>> list_memories(std::size_t limit) const override {
        return store_.list_memories("", limit);
    }

    Result<std::vector<storage::MemoryRecord>> search_memories(const std::string& query,
                                                               std::size_t limit) const override {
        return store_.search_memories(query, "", limit);
    }

    Status delete_memory(std::int64_t id) override {
        return store_.delete_memory(id);
    }

    std::vector<std::string> recent_logs(std::size_t max_lines) const override {
        const auto log_path = Logging::log_file_path();
        std::ifstream f(log_path);
        if (!f.is_open()) {
            return {};
        }
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(f, line)) {
            lines.push_back(std::move(line));
        }
        if (lines.size() > max_lines) {
            lines.erase(lines.begin(), lines.begin() + static_cast<std::ptrdiff_t>(lines.size() - max_lines));
        }
        return lines;
    }

private:
    mutable std::mutex cfg_mutex_;
    AxiosConfig config_;
    hardware::HardwareMonitor hw_;
    memory::MemoryManager mem_mgr_;
    std::unique_ptr<inference::IInferenceBackend> backend_;
    models::ModelManager model_mgr_;
    scheduler::ResourceScheduler scheduler_;
    storage::MemoryStore store_;
};

}  // namespace

std::unique_ptr<IRuntimeService> create_runtime_service(const AxiosConfig& config) {
    return std::make_unique<AxiosRuntimeService>(config);
}

}  // namespace axios::core
