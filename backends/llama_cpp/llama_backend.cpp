#include "llama_cpp/llama_backend.hpp"
#include "axios/core/logging.hpp"

#include <llama.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <vector>

namespace axios::inference {

namespace {

void silent_llama_log(ggml_log_level level, const char* text, void* /*user_data*/) {
    if (!text) return;
    if (level == GGML_LOG_LEVEL_ERROR) {
        AXIOS_LOG_ERROR("[llama.cpp] {}", text);
    } else if (level == GGML_LOG_LEVEL_WARN) {
        AXIOS_LOG_WARN("[llama.cpp] {}", text);
    } else if (level == GGML_LOG_LEVEL_DEBUG) {
        AXIOS_LOG_DEBUG("[llama.cpp] {}", text);
    }
}

bool ends_with(const std::string& str, const std::string& suffix) {
    return str.size() >= suffix.size() &&
           str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

LlamaBackend::~LlamaBackend() {
    shutdown();
}

std::string LlamaBackend::name() const {
    return supports_gpu() ? "llama.cpp (CPU + CUDA)" : "llama.cpp (CPU)";
}

bool LlamaBackend::supports_gpu() const {
#ifdef AXIOS_CUDA_ENABLED
    return llama_supports_gpu_offload();
#else
    return false;
#endif
}

core::Status LlamaBackend::initialize() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (backend_initialized_) {
        return core::Status::Ok();
    }

    llama_log_set(silent_llama_log, nullptr);
    llama_backend_init();
    backend_initialized_ = true;
    status_.store(ExecutionStatus::Idle);
    AXIOS_LOG_INFO("Initialized inference backend: {}", name());
    return core::Status::Ok();
}

void LlamaBackend::shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    unload_locked();
    if (backend_initialized_) {
        llama_backend_free();
        backend_initialized_ = false;
    }
    status_.store(ExecutionStatus::Uninitialized);
}

void LlamaBackend::unload_locked() {
    if (ctx_) {
        llama_free(ctx_);
        ctx_ = nullptr;
    }
    if (model_) {
        llama_model_free(model_);
        model_ = nullptr;
    }
    metadata_ = ModelMetadata{};
    active_gpu_layers_ = 0;
    active_context_length_ = 0;
    active_batch_size_ = 0;
    if (backend_initialized_) {
        status_.store(ExecutionStatus::Idle);
    }
}

core::Status LlamaBackend::load_model(const ModelLoadParams& params) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!backend_initialized_) {
        return core::Error::make(core::ErrorCode::BackendError,
                                 "Inference backend must be initialized before loading a model");
    }
    if (params.model_path.empty()) {
        return core::Error::make(core::ErrorCode::InvalidArgument, "Model path must not be empty");
    }

    std::error_code ec;
    const std::filesystem::path model_fs_path(params.model_path);
    if (!std::filesystem::exists(model_fs_path, ec) ||
        !std::filesystem::is_regular_file(model_fs_path, ec)) {
        return core::Error::make(core::ErrorCode::NotFound,
                                 "GGUF model file not found: " + params.model_path);
    }

    if (params.context_length == 0 || params.batch_size == 0 || params.threads == 0) {
        return core::Error::make(core::ErrorCode::InvalidArgument,
                                 "context_length, batch_size, and threads must be > 0");
    }

    unload_locked();
    status_.store(ExecutionStatus::Loading);

    llama_model_params mparams = llama_model_default_params();
    mparams.use_mmap = params.use_mmap;

    std::int32_t target_gpu_layers = 0;
    if (supports_gpu() && params.prefer_gpu) {
        target_gpu_layers = params.n_gpu_layers < 0 ? 999 : params.n_gpu_layers;
    }
    mparams.n_gpu_layers = target_gpu_layers;

    AXIOS_LOG_INFO("Loading GGUF model '{}' (n_gpu_layers={}, ctx={}, batch={}, threads={})",
                   params.model_path, target_gpu_layers, params.context_length,
                   params.batch_size, params.threads);

    model_ = llama_model_load_from_file(params.model_path.c_str(), mparams);
    if (!model_) {
        status_.store(ExecutionStatus::Error);
        return core::Error::make(core::ErrorCode::BackendError,
                                 "llama.cpp failed to load GGUF model: " + params.model_path);
    }

    llama_context_params cparams = llama_context_default_params();
    cparams.n_ctx = params.context_length;
    cparams.n_batch = params.batch_size;
    cparams.n_threads = static_cast<int32_t>(params.threads);
    cparams.n_threads_batch = static_cast<int32_t>(params.threads);

    ctx_ = llama_init_from_model(model_, cparams);
    if (!ctx_) {
        llama_model_free(model_);
        model_ = nullptr;
        status_.store(ExecutionStatus::Error);
        return core::Error::make(core::ErrorCode::BackendError,
                                 "llama.cpp failed to create context for model: " + params.model_path);
    }

    metadata_.name = model_fs_path.filename().string();
    metadata_.file_size_bytes = static_cast<std::uint64_t>(
        std::filesystem::file_size(model_fs_path, ec));
    metadata_.parameter_count = static_cast<std::uint64_t>(llama_model_n_params(model_));
    metadata_.train_context_length = static_cast<std::uint32_t>(llama_model_n_ctx_train(model_));
    metadata_.layer_count = static_cast<std::uint32_t>(llama_model_n_layer(model_));
    metadata_.embedding_size = static_cast<std::uint32_t>(llama_model_n_embd(model_));

    std::array<char, 256> desc_buf{};
    if (llama_model_desc(model_, desc_buf.data(), desc_buf.size()) > 0) {
        metadata_.architecture = desc_buf.data();
    }

    active_gpu_layers_ = target_gpu_layers;
    active_context_length_ = params.context_length;
    active_batch_size_ = params.batch_size;
    status_.store(ExecutionStatus::Ready);

    AXIOS_LOG_INFO("Model '{}' ready (layers={}, params={}, train_ctx={})",
                   metadata_.name, metadata_.layer_count,
                   metadata_.parameter_count, metadata_.train_context_length);
    return core::Status::Ok();
}

core::Status LlamaBackend::unload_model() {
    std::lock_guard<std::mutex> lock(mutex_);
    unload_locked();
    AXIOS_LOG_INFO("Unloaded model");
    return core::Status::Ok();
}

bool LlamaBackend::is_model_loaded() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return model_ != nullptr && ctx_ != nullptr;
}

ExecutionStatus LlamaBackend::status() const {
    return status_.load();
}

core::Result<ModelMetadata> LlamaBackend::metadata() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!model_) {
        return core::Error::make(core::ErrorCode::NotFound, "No model is currently loaded");
    }
    return metadata_;
}

std::int32_t LlamaBackend::active_gpu_layers() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return active_gpu_layers_;
}

core::Result<GenerationResult> LlamaBackend::generate(
    const GenerationParams& params,
    std::atomic<bool>& cancel_flag) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!model_ || !ctx_) {
        return core::Error::make(core::ErrorCode::NotFound,
                                 "Cannot generate: no model is loaded");
    }
    if (params.prompt.empty()) {
        return core::Error::make(core::ErrorCode::InvalidArgument,
                                 "Prompt must not be empty");
    }

    status_.store(ExecutionStatus::Generating);

    const llama_vocab* vocab = llama_model_get_vocab(model_);
    const int n_prompt = -llama_tokenize(
        vocab, params.prompt.c_str(), static_cast<int32_t>(params.prompt.size()),
        nullptr, 0, true, true);
    if (n_prompt <= 0) {
        status_.store(ExecutionStatus::Ready);
        return core::Error::make(core::ErrorCode::BackendError,
                                 "Failed to tokenize prompt");
    }

    std::vector<llama_token> prompt_tokens(static_cast<std::size_t>(n_prompt));
    if (llama_tokenize(vocab, params.prompt.c_str(), static_cast<int32_t>(params.prompt.size()),
                       prompt_tokens.data(), n_prompt, true, true) < 0) {
        status_.store(ExecutionStatus::Ready);
        return core::Error::make(core::ErrorCode::BackendError,
                                 "Failed to tokenize prompt into buffer");
    }

    if (static_cast<std::uint32_t>(n_prompt) >= active_context_length_) {
        status_.store(ExecutionStatus::Ready);
        return core::Error::make(core::ErrorCode::InvalidArgument,
                                 "Prompt length exceeds configured context length");
    }

    llama_memory_clear(llama_get_memory(ctx_), true);

    const auto t_start = std::chrono::steady_clock::now();

    // Evaluate prompt in batches
    for (std::size_t offset = 0; offset < prompt_tokens.size(); offset += active_batch_size_) {
        if (cancel_flag.load()) {
            status_.store(ExecutionStatus::Ready);
            GenerationResult cancelled_res;
            cancelled_res.prompt_tokens = static_cast<std::uint32_t>(n_prompt);
            cancelled_res.cancelled = true;
            cancelled_res.stop_reason = "cancelled";
            return cancelled_res;
        }
        const int chunk = static_cast<int>(
            std::min<std::size_t>(active_batch_size_, prompt_tokens.size() - offset));
        llama_batch batch = llama_batch_get_one(prompt_tokens.data() + offset, chunk);
        if (llama_decode(ctx_, batch) != 0) {
            status_.store(ExecutionStatus::Error);
            return core::Error::make(core::ErrorCode::BackendError,
                                     "llama_decode failed during prompt evaluation");
        }
    }

    const auto t_prompt_done = std::chrono::steady_clock::now();

    auto sparams = llama_sampler_chain_default_params();
    llama_sampler* sampler = llama_sampler_chain_init(sparams);
    if (params.temperature <= 0.0f) {
        llama_sampler_chain_add(sampler, llama_sampler_init_greedy());
    } else {
        llama_sampler_chain_add(sampler, llama_sampler_init_top_k(params.top_k));
        llama_sampler_chain_add(sampler, llama_sampler_init_top_p(params.top_p, 1));
        llama_sampler_chain_add(sampler, llama_sampler_init_temp(params.temperature));
        llama_sampler_chain_add(sampler, llama_sampler_init_dist(params.seed));
    }

    GenerationResult result;
    result.prompt_tokens = static_cast<std::uint32_t>(n_prompt);
    result.stop_reason = "max_tokens";

    for (std::uint32_t step = 0; step < params.max_tokens; ++step) {
        if (cancel_flag.load()) {
            status_.store(ExecutionStatus::Cancelling);
            result.cancelled = true;
            result.stop_reason = "cancelled";
            break;
        }

        const llama_token next_token = llama_sampler_sample(sampler, ctx_, -1);
        if (llama_vocab_is_eog(vocab, next_token)) {
            result.stop_reason = "eos";
            break;
        }

        std::array<char, 256> piece_buf{};
        const int piece_len = llama_token_to_piece(
            vocab, next_token, piece_buf.data(), static_cast<int32_t>(piece_buf.size()), 0, true);
        if (piece_len > 0) {
            const std::string piece(piece_buf.data(), static_cast<std::size_t>(piece_len));
            result.text += piece;
            ++result.generated_tokens;

            if (params.on_token && !params.on_token(piece)) {
                result.cancelled = true;
                result.stop_reason = "callback_stop";
                break;
            }

            bool hit_stop = false;
            for (const auto& stop : params.stop_sequences) {
                if (!stop.empty() && ends_with(result.text, stop)) {
                    result.text.erase(result.text.size() - stop.size());
                    result.stop_reason = "stop_sequence";
                    hit_stop = true;
                    break;
                }
            }
            if (hit_stop) {
                break;
            }
        }

        if (static_cast<std::uint32_t>(n_prompt) + result.generated_tokens >= active_context_length_) {
            result.stop_reason = "context_limit";
            break;
        }

        llama_token tok = next_token;
        llama_batch next_batch = llama_batch_get_one(&tok, 1);
        if (llama_decode(ctx_, next_batch) != 0) {
            llama_sampler_free(sampler);
            status_.store(ExecutionStatus::Error);
            return core::Error::make(core::ErrorCode::BackendError,
                                     "llama_decode failed during token generation");
        }
    }

    const auto t_gen_done = std::chrono::steady_clock::now();
    llama_sampler_free(sampler);

    result.prompt_eval_time_ms =
        std::chrono::duration<double, std::milli>(t_prompt_done - t_start).count();
    result.generation_time_ms =
        std::chrono::duration<double, std::milli>(t_gen_done - t_prompt_done).count();
    if (result.generation_time_ms > 0.0 && result.generated_tokens > 0) {
        result.tokens_per_second =
            (static_cast<double>(result.generated_tokens) * 1000.0) / result.generation_time_ms;
    }

    status_.store(ExecutionStatus::Ready);
    return result;
}

std::unique_ptr<IInferenceBackend> create_llama_backend() {
    return std::make_unique<LlamaBackend>();
}

}  // namespace axios::inference
