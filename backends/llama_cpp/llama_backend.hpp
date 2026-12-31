#pragma once

#include "axios/inference/inference_backend.hpp"

#include <atomic>
#include <mutex>

struct llama_model;
struct llama_context;

namespace axios::inference {

class LlamaBackend final : public IInferenceBackend {
public:
    LlamaBackend() = default;
    ~LlamaBackend() override;

    LlamaBackend(const LlamaBackend&) = delete;
    LlamaBackend& operator=(const LlamaBackend&) = delete;

    [[nodiscard]] std::string name() const override;
    [[nodiscard]] bool supports_gpu() const override;

    [[nodiscard]] core::Status initialize() override;
    void shutdown() override;

    [[nodiscard]] core::Status load_model(const ModelLoadParams& params) override;
    [[nodiscard]] core::Status unload_model() override;

    [[nodiscard]] bool is_model_loaded() const override;
    [[nodiscard]] ExecutionStatus status() const override;
    [[nodiscard]] core::Result<ModelMetadata> metadata() const override;
    [[nodiscard]] std::int32_t active_gpu_layers() const override;

    [[nodiscard]] core::Result<GenerationResult> generate(
        const GenerationParams& params,
        std::atomic<bool>& cancel_flag) override;

private:
    void unload_locked();

    mutable std::mutex mutex_;
    std::atomic<ExecutionStatus> status_{ExecutionStatus::Uninitialized};
    bool backend_initialized_ = false;
    llama_model* model_ = nullptr;
    llama_context* ctx_ = nullptr;
    ModelMetadata metadata_{};
    std::int32_t active_gpu_layers_ = 0;
    std::uint32_t active_context_length_ = 0;
    std::uint32_t active_batch_size_ = 0;
};

}  // namespace axios::inference
