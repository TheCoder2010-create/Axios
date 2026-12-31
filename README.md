# AXIOS — Intelligent AI. Efficient Computing.

AXIOS is a modular C++20 local AI runtime and infrastructure designed for consumer hardware (Windows 11 + WSL2, Intel CPU, NVIDIA RTX 4050 6GB VRAM, 16GB RAM).

## Implemented Capabilities (Phases 0–10)

- **Core Runtime & Config:** C++20 RAII runtime, `spdlog` rotating file logging, JSON config validation, CLI parser.
- **Hardware Monitoring:** Real CPU model/cores/utilization, system RAM, disk space, and dynamic NVIDIA NVML GPU/VRAM/temp/power monitoring.
- **Inference Engine:** Abstract `IInferenceBackend` + `llama.cpp v1.2.0` backend supporting GGUF models on CPU (AVX2/FMA) and NVIDIA CUDA (`sm_89`).
- **Memory Management Engine:** Explicit VRAM/RAM budgets, KV cache & overhead estimation, partial CPU/GPU layer offloading, pressure detection, and LRU eviction suggestions.
- **Model Manager:** Local GGUF registry (`data/models.json`), discovery, aliases, inspection, safe budget-checked loading/switching/unloading.
- **Persistent AI Memory:** SQLite (`WAL` mode) + model-independent vector embeddings (`HashEmbeddingProvider`) for cross-session search, tagging, export/import, and deletion.
- **Deterministic Scheduler:** Explainable rule-based placement (`RunFullGpu`, `RunHybridOffload`, `RunCpuOnly`, `EvictAndRun`, `Reject`).
- **Terminal Dashboard:** Non-blocking live `FTXUI` dashboard (`axios monitor`).

## Building (Windows MSVC + CUDA + Ninja)

From a **Developer Command Prompt for VS 2022** (`vcvars64.bat`):

```powershell
cmake -B build/win-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DAXIOS_ENABLE_CUDA=ON -DGGML_CCACHE=OFF
cmake --build build/win-release --parallel 4
ctest --test-dir build/win-release --output-on-failure
```

### Building the Qt 6 Desktop GUI (`axios-gui`)

Install **Qt 6.5+** (with `Qt Quick` / `Qt Quick Controls 2` for MSVC x64) and pass its path via `CMAKE_PREFIX_PATH`:

```powershell
cmake -B build/win-release -DCMAKE_PREFIX_PATH="C:\Qt\6.8.0\msvc2022_64" -DAXIOS_BUILD_GUI=ON
cmake --build build/win-release --target axios axios-gui --parallel 4
```

## CLI Reference

```powershell
# Initialization & Diagnostics
axios version
axios init
axios config validate
axios doctor

# Hardware & Status
axios hardware
axios hardware gpu
axios hardware memory
axios status

# Models
axios models list
axios models register <path.gguf> [alias]
axios models inspect <model>
axios models load <model>
axios models switch <model>

# Inference
axios run <model.gguf> --prompt "Explain RAII" --ctx 2048 --max-tokens 128
axios chat <model.gguf>

# Memory & Scheduler
axios memory status
axios memory add "User prefers C++20" "cpp,prefs"
axios memory search "C++20"
axios memory list
axios memory export data/memories.json
axios memory delete <id>
axios scheduler status
axios scheduler recommend <model>
axios scheduler explain

# Monitoring & Benchmarks
axios monitor
axios benchmark [model.gguf]
axios logs
```

## Known Limitations

- No GGUF model weights are bundled in the repository; pass any local `.gguf` model to `axios run`, `axios chat`, `axios models register`, or `axios benchmark`.
- `sqlite-vec` native extension is not loaded; vector similarity search uses `memory_vectors` BLOBs in SQLite with `HashEmbeddingProvider` cosine similarity.
- WSL2/Linux compilation paths are implemented and covered by `.github/workflows/ci.yml` but were not executed locally (WSL2 was inaccessible in the inspection environment).
