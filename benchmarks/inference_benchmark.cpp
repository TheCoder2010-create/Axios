#include "axios/core/config.hpp"
#include "axios/core/version.hpp"
#include "axios/hardware/hardware_monitor.hpp"
#include "axios/inference/inference_backend.hpp"
#include "axios/memory/memory_manager.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr std::uint64_t kMiB = 1024ULL * 1024ULL;

struct BenchConfigCase {
    std::string group;
    std::string name;
    std::int32_t gpu_layers;
    std::uint32_t context_length;
    bool prefer_gpu;
};

struct BenchRunRecord {
    std::string group;
    std::string name;
    int repetition = 0;
    std::int32_t gpu_layers = 0;
    std::uint32_t context_length = 0;
    bool success = false;
    std::string status_note;
    double load_time_ms = 0.0;
    std::uint32_t prompt_tokens = 0;
    double prompt_eval_ms = 0.0;
    double prompt_tok_per_sec = 0.0;
    std::uint32_t generated_tokens = 0;
    double gen_time_ms = 0.0;
    double gen_tok_per_sec = 0.0;
    std::uint64_t peak_vram_mib = 0;
    std::uint64_t peak_ram_mib = 0;
    double cpu_util_pct = 0.0;
    std::uint32_t gpu_util_pct = 0;
    std::uint32_t gpu_temp_c = 0;
};

std::string csv_escape(const std::string& s) {
    if (s.find_first_of(",\"\n") == std::string::npos) return s;
    std::string out = "\"";
    for (char c : s) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    out += "\"";
    return out;
}

void write_reports(const std::filesystem::path& out_dir,
                   const std::string& model_path,
                   const axios::hardware::HardwareSnapshot& hw,
                   const std::vector<BenchRunRecord>& records,
                   const std::string& global_note) {
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);

    const auto csv_path = out_dir / "inference_results.csv";
    {
        std::ofstream csv(csv_path, std::ios::trunc);
        csv << "group,config_name,repetition,gpu_layers,context_length,success,status_note,"
               "load_time_ms,prompt_tokens,prompt_eval_ms,prompt_tok_per_sec,"
               "generated_tokens,gen_time_ms,gen_tok_per_sec,"
               "peak_vram_mib,peak_ram_mib,cpu_util_pct,gpu_util_pct,gpu_temp_c\n";
        for (const auto& r : records) {
            csv << csv_escape(r.group) << ','
                << csv_escape(r.name) << ','
                << r.repetition << ','
                << r.gpu_layers << ','
                << r.context_length << ','
                << (r.success ? "true" : "false") << ','
                << csv_escape(r.status_note) << ','
                << std::fixed << std::setprecision(2)
                << r.load_time_ms << ','
                << r.prompt_tokens << ','
                << r.prompt_eval_ms << ','
                << r.prompt_tok_per_sec << ','
                << r.generated_tokens << ','
                << r.gen_time_ms << ','
                << r.gen_tok_per_sec << ','
                << r.peak_vram_mib << ','
                << r.peak_ram_mib << ','
                << r.cpu_util_pct << ','
                << r.gpu_util_pct << ','
                << r.gpu_temp_c << '\n';
        }
    }

    const auto md_path = out_dir / "INFERENCE_BENCHMARK.md";
    {
        std::ofstream md(md_path, std::ios::trunc);
        md << "# AXIOS Inference Performance Benchmark\n\n"
           << "**Runtime:** " << axios::core::get_version_info().format() << "\n"
           << "**OS:** " << hw.os_name << "\n"
           << "**CPU:** " << hw.cpu.model_name << " (" << hw.cpu.logical_cores << " logical cores)\n"
           << "**System RAM:** " << (hw.memory.total_bytes / kMiB) << " MiB total ("
           << (hw.memory.available_bytes / kMiB) << " MiB available at start)\n";
        if (hw.gpu.available && !hw.gpu.devices.empty()) {
            const auto& g = hw.gpu.devices[0];
            md << "**GPU:** " << g.name << " (" << (g.vram_total_bytes / kMiB)
               << " MiB VRAM, Driver " << hw.gpu.driver_version << ")\n";
        } else {
            md << "**GPU:** Unavailable (" << hw.gpu.unavailable_reason << ")\n";
        }
        md << "**Model:** " << (model_path.empty() ? "(none provided)" : model_path) << "\n\n";

        if (!global_note.empty()) {
            md << "## Execution Status\n\n" << global_note << "\n\n";
        }

        md << "## Benchmark Results\n\n";
        if (records.empty()) {
            md << "_No benchmark repetitions were executed._\n\n";
        } else {
            md << "| Group | Config | Rep | GPU Layers | Ctx | Status | Load (ms) | Prompt (tok/s) | Gen (tok/s) | Peak VRAM (MiB) | Peak RAM (MiB) | Temp (C) |\n"
               << "|---|---|---:|---:|---:|---|---:|---:|---:|---:|---:|---:|\n";
            for (const auto& r : records) {
                md << "| " << r.group << " | " << r.name << " | " << r.repetition
                   << " | " << r.gpu_layers << " | " << r.context_length
                   << " | " << (r.success ? "PASS" : "FAIL: " + r.status_note)
                   << " | " << std::fixed << std::setprecision(1) << r.load_time_ms
                   << " | " << r.prompt_tok_per_sec
                   << " | " << r.gen_tok_per_sec
                   << " | " << r.peak_vram_mib
                   << " | " << r.peak_ram_mib
                   << " | " << r.gpu_temp_c << " |\n";
            }
            md << "\n";
        }

        md << "## Reproducing\n\n"
           << "```powershell\n"
           << ".\\build\\win-debug\\axios_bench.exe path\\to\\model.gguf\n"
           << "```\n";
    }
}

}  // namespace

int main(int argc, char* argv[]) {
    const std::filesystem::path out_dir = "benchmarks/results";
    axios::hardware::HardwareMonitor hw_mon;
    auto hw_init = hw_mon.snapshot(".");
    if (!hw_init) {
        std::cerr << "Hardware monitor error: " << hw_init.error().format() << '\n';
        return 1;
    }

    if (argc < 2) {
        const std::string note =
            "Incomplete: No full-weight `.gguf` model file was supplied (and AXIOS does not "
            "download models without explicit user permission). Place a local GGUF model in "
            "`models/` and pass its path to `axios_bench.exe <model.gguf>` to run Configurations A–D.";
        write_reports(out_dir, "", hw_init.value(), {}, note);
        std::cout << note << "\nGenerated empty report skeletons in benchmarks/results/.\n";
        return 0;
    }

    const std::string model_path = argv[1];
    const std::string prompt =
        "Explain the differences between CPU memory and GPU VRAM in local LLM inference, "
        "covering bandwidth, latency, and KV-cache sizing in three concise paragraphs.";
    constexpr std::uint32_t kMaxTokens = 64;
    constexpr int kRepetitions = 3;

    auto backend = axios::inference::create_llama_backend();
    if (auto s = backend->initialize(); !s) {
        std::cerr << "Backend init failed: " << s.error().format() << '\n';
        return 1;
    }

    const auto cfg = axios::core::AxiosConfig::defaults();
    axios::memory::MemoryManager mem_mgr(cfg.memory);

    const std::vector<BenchConfigCase> cases = {
        {"A", "CPU-only", 0, 2048, false},
        {"B", "GPU-max-safe", -1, 2048, true},
        {"C", "Mixed-8-layers", 8, 2048, true},
        {"C", "Mixed-16-layers", 16, 2048, true},
        {"D", "Context-1024", -1, 1024, true},
        {"D", "Context-2048", -1, 2048, true},
        {"D", "Context-4096", -1, 4096, true},
    };

    std::vector<BenchRunRecord> records;

    for (const auto& c : cases) {
        auto hw_now = hw_mon.snapshot(".");
        if (!hw_now) continue;

        // Safety check via MemoryManager before risking instability
        std::error_code ec;
        const auto file_bytes = std::filesystem::file_size(model_path, ec);
        axios::memory::ModelMemoryRequest mreq;
        mreq.file_size_bytes = file_bytes;
        mreq.context_length = c.context_length;
        mreq.requested_gpu_layers = c.gpu_layers;
        mreq.prefer_gpu = c.prefer_gpu;
        const auto est = mem_mgr.estimate_model(mreq, hw_now.value());

        if (!est.fits_in_budget) {
            BenchRunRecord skipped;
            skipped.group = c.group;
            skipped.name = c.name;
            skipped.repetition = 0;
            skipped.gpu_layers = est.recommended_gpu_layers;
            skipped.context_length = c.context_length;
            skipped.success = false;
            skipped.status_note = "Skipped: exceeds safe memory budget";
            records.push_back(skipped);
            continue;
        }

        const std::int32_t safe_layers =
            c.prefer_gpu ? (c.gpu_layers < 0 ? est.recommended_gpu_layers
                                             : std::min(c.gpu_layers, est.recommended_gpu_layers))
                         : 0;

        axios::inference::ModelLoadParams lp;
        lp.model_path = model_path;
        lp.context_length = c.context_length;
        lp.batch_size = cfg.inference.default_batch_size;
        lp.threads = cfg.inference.default_threads;
        lp.prefer_gpu = c.prefer_gpu;
        lp.n_gpu_layers = safe_layers;

        // 1 warm-up + 3 measured repetitions
        for (int rep = 0; rep <= kRepetitions; ++rep) {
            const auto t_load0 = std::chrono::steady_clock::now();
            auto load_s = backend->load_model(lp);
            const auto t_load1 = std::chrono::steady_clock::now();
            const double load_ms =
                std::chrono::duration<double, std::milli>(t_load1 - t_load0).count();

            if (!load_s) {
                if (rep > 0) {
                    BenchRunRecord rec;
                    rec.group = c.group;
                    rec.name = c.name;
                    rec.repetition = rep;
                    rec.gpu_layers = safe_layers;
                    rec.context_length = c.context_length;
                    rec.success = false;
                    rec.status_note = load_s.error().message;
                    records.push_back(rec);
                }
                break;
            }

            axios::inference::GenerationParams gp;
            gp.prompt = prompt;
            gp.max_tokens = kMaxTokens;
            gp.temperature = 0.0f;
            std::atomic<bool> cancel{false};
            auto gen_res = backend->generate(gp, cancel);
            auto hw_post = hw_mon.snapshot(".");
            (void)backend->unload_model();

            if (rep == 0) {
                continue;  // warm-up run
            }

            BenchRunRecord rec;
            rec.group = c.group;
            rec.name = c.name;
            rec.repetition = rep;
            rec.gpu_layers = safe_layers;
            rec.context_length = c.context_length;
            rec.load_time_ms = load_ms;

            if (gen_res) {
                const auto& r = gen_res.value();
                rec.success = true;
                rec.status_note = r.stop_reason;
                rec.prompt_tokens = r.prompt_tokens;
                rec.prompt_eval_ms = r.prompt_eval_time_ms;
                rec.prompt_tok_per_sec =
                    r.prompt_eval_time_ms > 0.0
                        ? (static_cast<double>(r.prompt_tokens) * 1000.0) / r.prompt_eval_time_ms
                        : 0.0;
                rec.generated_tokens = r.generated_tokens;
                rec.gen_time_ms = r.generation_time_ms;
                rec.gen_tok_per_sec = r.tokens_per_second;
            } else {
                rec.success = false;
                rec.status_note = gen_res.error().message;
            }

            if (hw_post) {
                rec.peak_ram_mib = hw_post.value().memory.used_bytes / kMiB;
                rec.cpu_util_pct = hw_post.value().cpu.utilization_percent.value_or(0.0);
                if (hw_post.value().gpu.available && !hw_post.value().gpu.devices.empty()) {
                    const auto& g = hw_post.value().gpu.devices[0];
                    rec.peak_vram_mib = g.vram_used_bytes / kMiB;
                    rec.gpu_util_pct = g.gpu_utilization_percent.value_or(0);
                    rec.gpu_temp_c = g.temperature_celsius.value_or(0);
                }
            }
            records.push_back(rec);
        }
    }

    backend->shutdown();
    write_reports(out_dir, model_path, hw_init.value(), records,
                  "Completed sequential benchmark suite (1 warm-up + 3 measured repetitions per configuration).");
    std::cout << "Benchmark complete. Results written to benchmarks/results/\n";
    return 0;
}
