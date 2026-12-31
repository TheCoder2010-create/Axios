# AXIOS

**Intelligent AI. Efficient Computing.**

AXIOS is a modular C++20 local AI runtime and infrastructure designed for consumer hardware (starting with Windows 11 + WSL2, Intel CPU, NVIDIA RTX 4050 6GB VRAM, 16GB RAM).

## Current Status

- **Phase 0 (Environment Inspection):** Complete ([ENVIRONMENT_REPORT.md](ENVIRONMENT_REPORT.md))
- **Phase 1 (Foundation):** Complete (CMake C++20 build, error handling, `spdlog` logging, JSON configuration loader, core runtime lifecycle, CLI parser, `axios` executable, and 19 GoogleTest unit tests)
- **Phase 2 (Hardware Detection):** Complete (Real CPU, RAM, and disk detection on Windows/Linux + dynamic NVIDIA NVML GPU/VRAM/utilization/temperature/power monitoring; `axios hardware`, `axios hardware gpu`, `axios hardware memory`, `axios status`)
- **Next:** Phase 3 — Inference integration (`llama.cpp` + GGUF + CPU/CUDA)

## Building (Windows MSVC + Ninja)

From a **Developer Command Prompt for VS 2022** (or after running `vcvars64.bat`):

```powershell
cmake -B build/win-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DCMAKE_CXX_FLAGS_DEBUG="/MDd /Z7 /Ob0 /Od /RTC1" -DCMAKE_C_FLAGS_DEBUG="/MDd /Z7 /Ob0 /Od /RTC1"
cmake --build build/win-debug --parallel 4
ctest --test-dir build/win-debug --output-on-failure
```

## Quick Start (Phase 1)

```powershell
.\build\win-debug\axios.exe version
.\build\win-debug\axios.exe init
.\build\win-debug\axios.exe config validate
.\build\win-debug\axios.exe doctor
```
