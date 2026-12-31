# MASTER BUILD PROMPT — AXIOS
## Build a Complete Local AI Runtime from Scratch to Production-Ready MVP

Act as a senior C++ systems engineer, GPU computing engineer, AI infrastructure architect, and open-source maintainer.

Your responsibility is to design, implement, test, optimize, document, and prepare **AXIOS** as a complete open-source software project.

Do not just generate a project structure or write a roadmap. Actually implement the software, compile it, run tests, fix errors, and deliver a working application.

---

# 1. PROJECT IDENTITY

**Project:** AXIOS  
**Category:** Local AI Runtime & Infrastructure  
**Tagline:** Intelligent AI. Efficient Computing.

**Mission:**

Build an intelligent local AI computing runtime that allows developers to run multiple local LLMs while efficiently managing GPU VRAM, system RAM, CPU resources, model loading, inference workloads, and persistent shared memory.

AXIOS should make local AI more accessible on consumer hardware.

The central idea:

> Don't just run AI models. Manage the entire local AI computing environment.

AXIOS is not intended to be another basic model downloader or Ollama clone.

Its differentiating capabilities should include:

1. Hardware-aware resource management.
2. Intelligent CPU/GPU memory placement.
3. Multi-model lifecycle management.
4. Shared persistent memory across model sessions.
5. Resource-aware workload scheduling.
6. Live hardware monitoring.
7. A powerful terminal-first developer interface.

# 2. DEVELOPMENT ENVIRONMENT

Build the first version for this hardware:

- Operating system: Windows 11 + WSL2.
- CPU: Intel.
- GPU: NVIDIA RTX 4050 Laptop GPU.
- GPU VRAM: 6GB.
- System RAM: 16GB.
- Development environment: VS Code / Windows Terminal / WSL2.
- Primary language: C++20.

Design the software so it can eventually support other NVIDIA GPUs, Linux workstations, AMD GPUs, and Apple Silicon through independent hardware backends.

Do not assume that hardware capabilities are identical across platforms.

# 3. TECHNOLOGY STACK

Use the following technologies:

| Component | Technology |
|---|---|
| Programming language | C++20 |
| Build system | CMake |
| Compiler | GCC / Clang / MSVC |
| GPU acceleration | CUDA |
| Inference backend | llama.cpp |
| Model format | GGUF |
| Terminal UI | FTXUI |
| Database | SQLite |
| Vector search | sqlite-vec |
| GPU monitoring | NVIDIA NVML |
| Testing | GoogleTest |
| Logging | spdlog |
| JSON | nlohmann/json |
| Dependency management | CMake FetchContent or pinned dependencies |
| CI/CD | GitHub Actions |

Use stable, compatible dependency versions and pin them.

Do not introduce unnecessary Python dependencies into the core runtime.

# 4. SYSTEM ARCHITECTURE

Design AXIOS using modular architecture.

The core system must contain these modules:

### A. Core Runtime

Responsible for:
- Runtime initialization.
- Configuration management.
- Component lifecycle.
- Error handling.
- Logging.
- Shutdown and cleanup.
- Runtime state.

### B. Inference Engine

Integrate llama.cpp as the first inference backend.

Responsibilities:
- Load GGUF models.
- Execute inference.
- Configure context length.
- Configure GPU layers.
- Configure batch size.
- Support CPU and CUDA execution.
- Handle inference cancellation.
- Track model execution status.

Create an abstract inference backend interface.

Do not tightly couple the entire application to llama.cpp.

Future backends must be independently implementable.

### C. Memory Management Engine

This is one of the most important components.

Implement:

- GPU VRAM monitoring.
- System RAM monitoring.
- Model memory estimation.
- Model allocation tracking.
- Memory pressure detection.
- CPU/GPU offloading configuration.
- Model unloading.
- Safe model switching.
- Memory usage reporting.
- Configurable memory limits.

The runtime should estimate whether a model can run using available hardware resources.

When insufficient VRAM is available, allow supported CPU/GPU layer offloading through the inference backend.

Do not pretend that CPU RAM and GPU VRAM are physically unified.

Make memory placement and transfer costs explicit.

### D. Model Manager

Responsibilities:

- Register local models.
- List installed models.
- Inspect model metadata.
- Load models.
- Unload models.
- Switch models.
- Track model status.
- Maintain model configurations.
- Support model aliases.
- Support multiple model sessions where resources permit.

Initially support GGUF.

Model downloads must be optional and use trusted model repositories.

Never download arbitrary executables or execute untrusted model-related scripts.

### E. Hardware Monitoring

Monitor:

- GPU utilization.
- GPU memory utilization.
- GPU temperature.
- GPU power when available.
- CPU utilization.
- System RAM usage.
- Available RAM.
- Process memory.
- Disk usage.
- Inference throughput.

Use NVML for NVIDIA monitoring.

Use platform-specific abstractions for CPU, RAM, and other hardware information.

The application must still start when NVIDIA monitoring is unavailable.

### F. Intelligent Scheduler

Create a resource-aware scheduler.

It should:

1. Inspect available resources.
2. Estimate the memory requirements of a model.
3. Determine possible execution configurations.
4. Recommend GPU layers and CPU offloading.
5. Prevent unsafe resource overcommitment.
6. Prioritize active inference sessions.
7. Suggest unloading inactive models.
8. Handle model-switching requests.

Initially, implement deterministic rule-based scheduling.

Do not introduce unnecessary AI-based scheduling.

Every scheduling decision should be explainable.

### G. Persistent AI Memory

Implement a shared memory system.

Use SQLite for persistent storage.

Support:

- Project-level memory.
- Session history.
- Conversation storage.
- Memory tagging.
- Memory search.
- Context retrieval.
- Model-independent memory access.
- Memory deletion.
- Import/export.

Add vector retrieval through sqlite-vec after the basic storage layer works.

Use an embedding interface so different embedding backends can be added later.

Do not assume that every model uses the same tokenizer or embedding space.

Separate memory storage from inference execution.

### H. Terminal Interface

Use FTXUI to create a polished interactive terminal application.

The interface should display:

- Active models.
- GPU utilization.
- VRAM usage.
- CPU utilization.
- RAM usage.
- Inference status.
- Token generation speed.
- Model loading status.
- Scheduler decisions.
- Memory usage.

Provide an interactive dashboard and command-line interface.

The terminal experience should feel like a professional systems administration tool.

# 5. COMMAND-LINE INTERFACE

Implement the following command structure.

Initialization:

    axios init
    axios config
    axios version
    axios doctor

Hardware:

    axios hardware
    axios hardware gpu
    axios hardware memory
    axios status

Models:

    axios models list
    axios models inspect <model>
    axios models register <path>
    axios models load <model>
    axios models unload <model>
    axios models switch <model>

Inference:

    axios run <model>
    axios chat
    axios sessions list
    axios sessions stop <session>

Memory:

    axios memory status
    axios memory add <text>
    axios memory search <query>
    axios memory list
    axios memory export
    axios memory delete <id>

Scheduling:

    axios scheduler status
    axios scheduler recommend <model>
    axios scheduler explain

Monitoring:

    axios monitor
    axios benchmark
    axios logs

Provide helpful error messages and command examples.

# 6. PROJECT STRUCTURE

Create a clean repository structure.

    axios/
    |
    ├── CMakeLists.txt
    ├── CMakePresets.json
    ├── README.md
    ├── LICENSE
    ├── CONTRIBUTING.md
    ├── SECURITY.md
    ├── .gitignore
    |
    ├── include/
    │   └── axios/
    │       ├── core/
    │       ├── inference/
    │       ├── memory/
    │       ├── models/
    │       ├── scheduler/
    │       ├── hardware/
    │       ├── monitoring/
    │       ├── storage/
    │       └── terminal/
    |
    ├── src/
    │   ├── core/
    │   ├── inference/
    │   ├── memory/
    │   ├── models/
    │   ├── scheduler/
    │   ├── hardware/
    │   ├── monitoring/
    │   ├── storage/
    │   ├── terminal/
    │   └── main.cpp
    |
    ├── backends/
    │   ├── llama_cpp/
    │   ├── cuda/
    │   └── cpu/
    |
    ├── config/
    |
    ├── tests/
    │   ├── unit/
    │   ├── integration/
    │   └── benchmarks/
    |
    ├── benchmarks/
    |
    ├── examples/
    |
    ├── scripts/
    |
    ├── docs/
    |
    └── .github/
        └── workflows/

You may improve this structure when there is a clear engineering reason.

Keep public interfaces, implementation details, and platform-specific code separated.

# 7. DEVELOPMENT PHASES

Implement the project in the following order.

Do not skip phases.

## Phase 0 — Environment inspection

Before writing code:

1. Inspect the operating system.
2. Identify the compiler.
3. Identify the CMake version.
4. Check Git.
5. Check CUDA Toolkit availability.
6. Check NVIDIA driver availability.
7. Detect GPU model and VRAM.
8. Detect available system RAM.
9. Check WSL2 configuration.
10. Identify missing dependencies.

Generate an environment report.

Do not install or change system software without explaining what is required.

Create a dependency installation guide.

## Phase 1 — Foundation

Implement:

- CMake project.
- C++20 configuration.
- Application entry point.
- Logging.
- Configuration loader.
- Core runtime.
- Error handling.
- CLI argument parsing.
- Version information.

Acceptance criteria:

- Project compiles.
- Application starts.
- Version command works.
- Configuration loads.
- Logs are generated.
- Basic tests pass.

## Phase 2 — Hardware detection

Implement:

- NVIDIA GPU detection.
- VRAM detection.
- GPU utilization.
- CPU information.
- System RAM detection.
- Available RAM reporting.
- Hardware capability reporting.

Acceptance criteria:

    axios hardware

Must return real hardware information.

Never return fabricated hardware values.

## Phase 3 — Inference integration

Integrate llama.cpp.

Implement:

- Backend initialization.
- GGUF model loading.
- CPU inference.
- CUDA inference where supported.
- GPU layer configuration.
- Context configuration.
- Token generation.
- Model unloading.

Acceptance criteria:

Successfully load and run a real GGUF model.

If CUDA is unavailable, CPU inference must remain functional.

## Phase 4 — Memory management

Implement:

- Resource tracking.
- Memory estimation.
- GPU memory limits.
- System RAM limits.
- CPU/GPU offloading configuration.
- Memory pressure detection.
- Model unloading and switching.
- Resource allocation reporting.

Acceptance criteria:

The application can identify when a model cannot safely fit in the configured resource budget and explain the available alternatives.

## Phase 5 — Model management

Implement:

- Model registry.
- Local model discovery.
- Metadata inspection.
- Model aliases.
- Model configurations.
- Model lifecycle management.

Acceptance criteria:

Users can register, inspect, load, list and unload GGUF models.

## Phase 6 — Shared AI memory

Implement:

- SQLite database.
- Conversation storage.
- Project memory.
- Memory tagging.
- Search.
- Embedding interface.
- Vector retrieval.
- Context retrieval.

Acceptance criteria:

A second model session can retrieve relevant information saved by a previous session.

Add privacy-conscious local storage and deletion controls.

## Phase 7 — Scheduler

Implement:

- Resource-aware model selection.
- Memory requirement estimation.
- GPU layer recommendations.
- Model switching recommendations.
- Resource prioritization.
- Explainable scheduling.

Acceptance criteria:

Scheduler decisions must be reproducible and accompanied by explanations.

## Phase 8 — Terminal dashboard

Implement an interactive FTXUI dashboard.

Include:

- Hardware dashboard.
- Model management.
- Active inference sessions.
- Memory monitoring.
- Scheduler status.
- Live system metrics.

Acceptance criteria:

The dashboard updates without freezing inference or blocking the application.

## Phase 9 — Testing and optimization

Implement:

- Unit tests.
- Integration tests.
- Backend tests.
- Memory management tests.
- Scheduler tests.
- Database tests.
- CLI tests.
- Performance benchmarks.

Benchmark:

1. CPU-only inference.
2. CUDA inference.
3. Mixed CPU/GPU inference.
4. Different quantizations.
5. Model loading time.
6. Memory consumption.
7. Token generation throughput.
8. Model switching.
9. Long-running sessions.

Record actual measurements.

Never fabricate benchmark results.

## Phase 10 — Packaging and release

Prepare:

- Release build.
- Installation scripts.
- Configuration templates.
- Dependency checks.
- Example model configurations.
- Complete README.
- Architecture documentation.
- Build instructions.
- Troubleshooting guide.
- Benchmark report.
- GitHub Actions workflows.
- Release checklist.

Provide a clear first-time installation experience.

# 8. PERFORMANCE AND RESOURCE CONSTRAINTS

Optimize for consumer hardware.

The initial target is an RTX 4050 with 6GB VRAM and 16GB system RAM.

Prioritize:

- Low memory overhead.
- Efficient model loading.
- Safe resource allocation.
- Minimal background CPU usage.
- Efficient CUDA execution.
- Bounded memory usage.
- Predictable model unloading.
- Responsive terminal interface.

Test smaller quantized models first.

Do not promise that a model larger than available memory will run smoothly.

Do not sacrifice system stability for maximum GPU utilization.

# 9. ENGINEERING REQUIREMENTS

Follow professional C++ engineering standards.

- Use RAII.
- Use smart pointers.
- Avoid unnecessary global state.
- Avoid memory leaks.
- Handle exceptions safely.
- Use thread-safe components where required.
- Avoid blocking inference with monitoring operations.
- Use clear interfaces.
- Document important architectural decisions.
- Keep dependencies minimal.
- Pin third-party dependencies.
- Use secure file handling.
- Validate all user input.
- Never expose local model files or APIs unintentionally.
- Bind local services to loopback by default.
- Never execute untrusted downloaded files.

Add tests for failure conditions, not only successful execution.

# 10. IMPORTANT DEVELOPMENT RULES

These instructions are mandatory.

1. Do not just generate documentation. Implement the actual software.
2. Do not create empty placeholder modules and claim they are complete.
3. Do not fake GPU monitoring, memory management, or inference.
4. Do not claim CUDA works without testing it.
5. Do not silently skip failed tests.
6. Do not overwrite existing user files.
7. Do not download large models without permission.
8. Do not hardcode machine-specific paths.
9. Do not build the entire system in one giant source file.
10. Do not implement unnecessary features before the MVP works.

At the end of every phase:

- Compile the project.
- Run relevant tests.
- Fix discovered problems.
- Update documentation.
- Report completed features.
- Report outstanding limitations.

If something cannot be implemented or tested in the current environment, explain exactly why.

Do not mark it complete.

# 11. FINAL ACCEPTANCE CRITERIA

AXIOS MVP is complete only when:

- It builds from source.
- It detects real hardware.
- It integrates a real inference backend.
- It loads and runs a GGUF model.
- It supports CPU and supported CUDA execution.
- It manages model loading and unloading.
- It reports actual GPU and system memory usage.
- It provides resource-aware execution recommendations.
- It stores persistent shared memory.
- It provides a functional terminal interface.
- It has automated tests.
- It has documented benchmarks.
- It has installation instructions.
- It can be cloned and built by another developer.

# 12. FINAL DELIVERABLES

When finished, provide:

1. Complete source code.
2. Compiled executable.
3. CMake build configuration.
4. Installation instructions for Windows and WSL2/Linux.
5. Dependency installation scripts.
6. Example GGUF model configuration.
7. CLI command reference.
8. Architecture documentation.
9. API/backend documentation.
10. Test results.
11. Hardware benchmark results.
12. Known limitations.
13. GitHub-ready README.
14. Release checklist.

Also provide exact commands for:

- Building AXIOS.
- Running AXIOS.
- Registering a model.
- Loading a model.
- Starting a chat.
- Checking hardware.
- Checking memory.
- Running benchmarks.

# 13. HOW TO START

Start immediately with Phase 0.

First inspect the actual development environment.

Then establish the repository and implement Phase 1.

Continue sequentially through the phases, using working software and passing tests as the gate for moving forward.

Do not stop after producing a plan.

If context limits or execution limits interrupt the work, create a detailed DEVELOPMENT_STATUS.md containing:

- Current phase.
- Implemented components.
- Files created or modified.
- Build status.
- Test status.
- Known issues.
- Exact next steps.

Resume from that file when continuing.

Your final objective is to deliver:

**AXIOS — A functional, tested, resource-aware local AI runtime built in C++20 for consumer hardware.**

Start by inspecting my machine and reporting the environment before making changes.