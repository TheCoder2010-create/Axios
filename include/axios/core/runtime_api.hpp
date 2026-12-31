#pragma once

#include "axios/core/config.hpp"
#include "axios/core/error.hpp"
#include "axios/hardware/hardware_info.hpp"
#include "axios/inference/inference_types.hpp"
#include "axios/memory/memory_types.hpp"
#include "axios/models/model_types.hpp"
#include "axios/scheduler/scheduler.hpp"
#include "axios/storage/memory_store.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace axios::core {

// Abstract Runtime API consumed by CLI, FTXUI TUI, and future Desktop UIs (e.g. Qt 6).
// Keeps all UI layers completely decoupled from backend implementations.
class IRuntimeService {
public:
    virtual ~IRuntimeService() = default;

    [[nodiscard]] virtual std::string version_banner() const = 0;
    [[nodiscard]] virtual AxiosConfig config() const = 0;
    [[nodiscard]] virtual Status update_config(const AxiosConfig& new_config) = 0;

    // Hardware & Memory
    [[nodiscard]] virtual Result<hardware::HardwareSnapshot> hardware_snapshot() const = 0;
    [[nodiscard]] virtual Result<memory::MemoryReport> memory_report() const = 0;

    // Models & Inference
    [[nodiscard]] virtual std::vector<models::ModelEntry> list_models() = 0;
    [[nodiscard]] virtual Result<models::ModelEntry> register_model(
        const std::string& path, const std::string& alias = "") = 0;
    [[nodiscard]] virtual Status load_model(
        const std::string& id_or_alias, const models::LoadModelOptions& opts = {}) = 0;
    [[nodiscard]] virtual Status unload_model() = 0;
    [[nodiscard]] virtual std::optional<std::string> active_model_id() const = 0;
    [[nodiscard]] virtual inference::ExecutionStatus inference_status() const = 0;
    [[nodiscard]] virtual Result<inference::GenerationResult> generate(
        const inference::GenerationParams& params, std::atomic<bool>& cancel_flag) = 0;

    // Scheduler
    [[nodiscard]] virtual Result<scheduler::ScheduleDecision> recommend_schedule(
        const std::string& id_or_alias_or_path,
        std::optional<std::uint32_t> context_length = std::nullopt) = 0;

    // Persistent AI Memory
    [[nodiscard]] virtual Result<std::int64_t> add_memory(
        const std::string& content, const std::string& tags = "") = 0;
    [[nodiscard]] virtual Result<std::vector<storage::MemoryRecord>> list_memories(
        std::size_t limit = 50) const = 0;
    [[nodiscard]] virtual Result<std::vector<storage::MemoryRecord>> search_memories(
        const std::string& query, std::size_t limit = 20) const = 0;
    [[nodiscard]] virtual Status delete_memory(std::int64_t id) = 0;

    // Logs
    [[nodiscard]] virtual std::vector<std::string> recent_logs(std::size_t max_lines = 100) const = 0;
};

[[nodiscard]] std::unique_ptr<IRuntimeService> create_runtime_service(const AxiosConfig& config);

}  // namespace axios::core
