#pragma once

#include "axios/core/error.hpp"
#include "axios/inference/inference_types.hpp"

#include <atomic>
#include <memory>
#include <string>

namespace axios::inference {

class IInferenceBackend {
public:
    virtual ~IInferenceBackend() = default;

    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual bool supports_gpu() const = 0;

    [[nodiscard]] virtual core::Status initialize() = 0;
    virtual void shutdown() = 0;

    [[nodiscard]] virtual core::Status load_model(const ModelLoadParams& params) = 0;
    [[nodiscard]] virtual core::Status unload_model() = 0;

    [[nodiscard]] virtual bool is_model_loaded() const = 0;
    [[nodiscard]] virtual ExecutionStatus status() const = 0;
    [[nodiscard]] virtual core::Result<ModelMetadata> metadata() const = 0;
    [[nodiscard]] virtual std::int32_t active_gpu_layers() const = 0;

    [[nodiscard]] virtual core::Result<GenerationResult> generate(
        const GenerationParams& params,
        std::atomic<bool>& cancel_flag) = 0;
};

[[nodiscard]] std::unique_ptr<IInferenceBackend> create_llama_backend();

}  // namespace axios::inference
