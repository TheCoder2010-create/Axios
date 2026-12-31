#include "axios/core/cli.hpp"
#include "axios/inference/inference_backend.hpp"

#include <atomic>
#include <cstdlib>
#include <gtest/gtest.h>

namespace axios::inference::testing {

TEST(InferenceBackendTest, InitializeAndShutdownLifecycle) {
    auto backend = create_llama_backend();
    ASSERT_NE(backend, nullptr);
    EXPECT_EQ(backend->status(), ExecutionStatus::Uninitialized);

    ASSERT_TRUE(backend->initialize().ok());
    EXPECT_EQ(backend->status(), ExecutionStatus::Idle);
    EXPECT_FALSE(backend->is_model_loaded());

#ifdef AXIOS_CUDA_ENABLED
    EXPECT_TRUE(backend->supports_gpu());
#endif

    backend->shutdown();
    EXPECT_EQ(backend->status(), ExecutionStatus::Uninitialized);
}

TEST(InferenceBackendTest, RejectsLoadBeforeInitialize) {
    auto backend = create_llama_backend();
    ModelLoadParams params;
    params.model_path = "nonexistent.gguf";
    auto res = backend->load_model(params);
    EXPECT_FALSE(res.ok());
    EXPECT_EQ(res.error().code, core::ErrorCode::BackendError);
}

TEST(InferenceBackendTest, RejectsMissingModelFile) {
    auto backend = create_llama_backend();
    ASSERT_TRUE(backend->initialize().ok());

    ModelLoadParams params;
    params.model_path = "does_not_exist_12345.gguf";
    auto res = backend->load_model(params);
    EXPECT_FALSE(res.ok());
    EXPECT_EQ(res.error().code, core::ErrorCode::NotFound);
    EXPECT_FALSE(backend->is_model_loaded());
}

TEST(InferenceBackendTest, RejectsGenerateWithoutLoadedModel) {
    auto backend = create_llama_backend();
    ASSERT_TRUE(backend->initialize().ok());

    GenerationParams gp;
    gp.prompt = "Hello";
    std::atomic<bool> cancel{false};
    auto res = backend->generate(gp, cancel);
    EXPECT_FALSE(res.ok());
    EXPECT_EQ(res.error().code, core::ErrorCode::NotFound);
}

TEST(InferenceCliTest, RunWithoutModelFailsGracefully) {
    const char* argv[] = {"axios", "run"};
    EXPECT_NE(core::CliApp::run(2, argv), 0);
}

TEST(InferenceCliTest, ParsesInferenceFlags) {
    const char* argv[] = {
        "axios", "run", "model.gguf", "--prompt", "hi", "--gpu-layers", "12",
        "--ctx", "2048", "--max-tokens", "64", "--cpu-only"};
    auto parsed = core::CliParser::parse(12, argv);
    ASSERT_TRUE(parsed.ok());
    EXPECT_EQ(parsed.value().command, "run");
    EXPECT_EQ(parsed.value().subcommand, "model.gguf");
    EXPECT_EQ(parsed.value().prompt.value_or(""), "hi");
    EXPECT_EQ(parsed.value().gpu_layers.value_or(0), 12);
    EXPECT_EQ(parsed.value().context_length.value_or(0), 2048U);
    EXPECT_EQ(parsed.value().max_tokens.value_or(0), 64U);
    EXPECT_TRUE(parsed.value().cpu_only);
}

}  // namespace axios::inference::testing
