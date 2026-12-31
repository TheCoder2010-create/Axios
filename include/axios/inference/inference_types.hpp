#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace axios::inference {

enum class ExecutionStatus {
    Uninitialized,
    Idle,
    Loading,
    Ready,
    Generating,
    Cancelling,
    Error
};

[[nodiscard]] std::string execution_status_to_string(ExecutionStatus status);

struct ModelLoadParams {
    std::string model_path;
    std::uint32_t context_length = 4096;
    std::uint32_t batch_size = 512;
    std::int32_t n_gpu_layers = -1;  // -1 = offload all possible, 0 = CPU only
    std::uint32_t threads = 6;
    bool use_mmap = true;
    bool prefer_gpu = true;
};

struct ModelMetadata {
    std::string name;
    std::string architecture;
    std::string quantization;
    std::uint64_t file_size_bytes = 0;
    std::uint64_t parameter_count = 0;
    std::uint32_t train_context_length = 0;
    std::uint32_t layer_count = 0;
    std::uint32_t embedding_size = 0;
};

struct GenerationParams {
    std::string prompt;
    std::uint32_t max_tokens = 256;
    float temperature = 0.7f;
    float top_p = 0.9f;
    std::int32_t top_k = 40;
    std::uint32_t seed = 0;
    std::vector<std::string> stop_sequences;
    std::function<bool(const std::string& token_piece)> on_token;
};

struct GenerationResult {
    std::string text;
    std::uint32_t prompt_tokens = 0;
    std::uint32_t generated_tokens = 0;
    double prompt_eval_time_ms = 0.0;
    double generation_time_ms = 0.0;
    double tokens_per_second = 0.0;
    bool cancelled = false;
    std::string stop_reason;
};

}  // namespace axios::inference
