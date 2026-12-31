# AXIOS — Phase 0 Environment Inspection Report

**Generated:** 2026-12-31  
**Workspace:** `d:\Axios`  
**Inspection Scope:** Read-only system inspection (no software installed, no settings modified, no models downloaded).

---

## 1. Executive Summary

**Verdict: Ready for native Windows C++20 + CUDA AXIOS development (with environment configuration notes).**

Your machine has the core hardware and toolchain components required to build and run AXIOS with real GPU acceleration (`NVIDIA GeForce RTX 4050 Laptop GPU`, `6141 MiB` VRAM, `CUDA Toolkit 13.3`, `MSVC 19.44`, `CMake 4.4.4`, `Ninja 1.13.2`, `Git 2.53.0`).

However, two important environment details must be accounted for before Phase 1:
1. **Compiler & PATH ordering:** WinLibs MinGW (`g++ 16.2.0`) is currently on the default `PATH`, whereas MSVC (`cl.exe 19.44.35230` from Visual Studio 2022 Build Tools) is **not** on the default `PATH`. On Windows, `nvcc` requires MSVC (`cl.exe`) as its host compiler—CUDA builds cannot use MinGW `g++`. Builds with CUDA enabled must configure CMake using the Visual Studio 2022 generator or a `vcvars64.bat`-initialized shell.
2. **WSL2 availability:** Execution is currently on **native Windows**. `wsl --list --verbose` returned `Wsl/E_ACCESSDENIED` in this sandboxed shell, and no WSL distributions were found in `HKCU:\Software\Microsoft\Windows\CurrentVersion\Lxss`. Native Windows is ready immediately; WSL2 Linux builds will require verifying/installing a WSL2 distribution outside the sandbox if needed later.

---

## 2. System & Hardware Profile

| Component | Detected Value | Verification Source |
|---|---|---|
| **Operating System** | Windows 11/10 Home Single Language (Version `26H2`, Build `26300`, `NT 10.0.26300.0`) | `HKLM:\...\CurrentVersion`, `[Environment]::OSVersion` |
| **Execution Environment** | Native Windows (PowerShell 5.1) | Shell environment |
| **WSL2 Status** | Not detected / inaccessible (`Wsl/E_ACCESSDENIED`; `Lxss` registry empty) | `wsl --list --verbose`, Registry |
| **CPU** | `Intel(R) Core(TM) 5 210H` (12 logical processors) | Registry `CentralProcessor\0`, `[Environment]::ProcessorCount` |
| **System RAM (Total)** | `15,980 MB` (~15.6 GB) | Win32 `GlobalMemoryStatusEx` |
| **System RAM (Available)** | `3,815 MB` (~3.7 GB free, 76% load at inspection time) | Win32 `GlobalMemoryStatusEx` |
| **GPU** | `NVIDIA GeForce RTX 4050 Laptop GPU` (WDDM) | `nvidia-smi` |
| **GPU VRAM** | `6,141 MiB` total (`5,630 MiB` free at inspection time) | `nvidia-smi` |
| **NVIDIA Driver / KMD** | `621.01` (CUDA UMD Version `13.5`) | `nvidia-smi` |
| **Disk Space (`D:\` Workspace)** | `148.74 GB` free / `282.48 GB` total | `[System.IO.DriveInfo]` |
| **Disk Space (`C:\` System)** | `36.96 GB` free / `192.11 GB` total | `[System.IO.DriveInfo]` |
| **Disk Space (`A:\`)** | `912.15 GB` free / `931.50 GB` total | `[System.IO.DriveInfo]` |

---

## 3. Installed Dependency List

| Tool / SDK | Version | Location | Status |
|---|---|---|---|
| **MSVC (`cl.exe`)** | `19.44.35230` (x64, VS 2022 BuildTools `14.44.35207`) | `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\bin\Hostx64\x64\cl.exe` | Installed (not on default `PATH`) |
| **Windows SDK** | `10.0.26100.0` | `C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0` | Installed |
| **GCC (`g++`)** | `16.2.0` (MinGW-w64 UCRT POSIX SEH) | WinLibs `mingw64\bin\g++.exe` | Installed (on `PATH`) |
| **CUDA Toolkit (`nvcc`)** | `13.3` (`V13.3.73`) | `D:\cuda gpu computing toolkit\bin\nvcc.exe` (`CUDA_PATH` set) | Installed |
| **NVML (`nvml.h` / `nvml.lib`)** | CUDA 13.3 SDK | `D:\cuda gpu computing toolkit\include\nvml.h`, `lib\x64\nvml.lib` | Installed |
| **CMake** | `4.4.4` | WinLibs `mingw64\bin\cmake.exe` | Installed (on `PATH`) |
| **Ninja** | `1.13.2` | WinLibs `mingw64\bin\ninja.exe` | Installed (on `PATH`) |
| **mingw32-make** | WinLibs bundled | WinLibs `mingw64\bin\mingw32-make.exe` | Installed (on `PATH`) |
| **Git** | `2.53.0.windows.2` | `C:\Program Files\Git\cmd\git.exe` | Installed (on `PATH`) |
| **Python / pip** | Python 3.15 | `C:\Python315\python.exe` | Installed |
| **IDE CLI (`code`)** | Cursor `code.cmd` | `c:\Users\ASUS\AppData\Local\Programs\cursor\resources\app\codeBin\code.cmd` | Installed |
| **Package Managers** | `winget`, `choco`, `scoop` | System / User paths | Installed |

---

## 4. Missing Dependencies

| Dependency | Required For | Notes |
|---|---|---|
| **Project Third-Party Libraries** (`llama.cpp`, `FTXUI`, `SQLite`, `sqlite-vec`, `GoogleTest`, `spdlog`, `nlohmann/json`) | AXIOS Core, Inference, Storage, UI, Tests | Not yet present in `d:\Axios`. Will be pinned and fetched via CMake `FetchContent` during Phase 1–8. |
| **Clang (`clang++`)** | Optional alternative compiler | Not installed (not required; MSVC + GCC are present). |
| **vcpkg / Conan** | Optional C++ package managers | Not installed (not required if using CMake `FetchContent`). |
| **WSL2 Linux Distro** | Linux/WSL2 cross-testing | Not detected/accessible in current environment. |

---

## 5. Compatibility Issues & Expected Build Limitations

1. **MinGW `g++` vs. CUDA `nvcc` on Windows:**
   - `nvcc` on Windows **only supports MSVC (`cl.exe`)** as the host compiler. Attempting to build CUDA targets with the default `PATH` (which picks up WinLibs `g++`) will fail.
   - **Mitigation:** Configure CMake with `-G "Visual Studio 17 2022" -A x64` or invoke CMake/Ninja from a VS 2022 x64 Native Tools (`vcvars64.bat`) environment.
2. **CUDA 13.3 + MSVC 19.44 + `llama.cpp`:**
   - CUDA 13.3 is very recent; some older pinned versions of `llama.cpp` may have CMake/CUDA flags or MSVC host-compiler version checks that need a compatible recent `llama.cpp` tag. We will pin a tested `llama.cpp` release tag that builds cleanly with CUDA 13.3 + MSVC 19.44.
3. **Available System RAM (`3,815 MB` free at inspection):**
   - Parallel compilation of `llama.cpp` CUDA kernels (`nvcc`) and C++20 targets with all 12 threads can exceed 4 GB of RAM and trigger heavy paging.
   - **Mitigation:** Cap parallel build jobs (e.g., `cmake --build build --parallel 4`) and close background memory-heavy apps before large CUDA builds or LLM runs.
4. **6 GB VRAM Ceiling (RTX 4050 Laptop GPU):**
   - With ~5.5 GB free VRAM, full-GPU inference is suited for 1B–4B models (or heavily quantized 7B Q4_K_M with small context). Larger models will require explicit CPU/GPU layer offloading, which AXIOS's Memory & Scheduler engines are specifically designed to manage.
5. **Network Access in Sandbox:**
   - CMake `FetchContent` requires network access to clone pinned GitHub dependencies. First-time configure will need network access (outside sandbox or pre-populated cache).

---

## 6. Recommended Development Environment & Commands

### Recommended Environment
- **Primary Target:** Native Windows 11/10 with **MSVC 19.44 (VS 2022 Build Tools)** + **CUDA Toolkit 13.3** + **CMake 4.4.4** + **Ninja 1.13.2** (or Visual Studio 2022 MSBuild generator).
- **Dependency Strategy:** CMake `FetchContent` with pinned release tags/commits (zero external `vcpkg`/`conan` setup required).
- **Secondary Target (Optional):** WSL2 Ubuntu 24.04 for Linux/GCC validation.

### Recommended Installation Commands (Only If Needed)
No mandatory tools are missing for native Windows development. If you also want WSL2 Linux testing or `vcpkg` later, you can run:

```powershell
# Optional: Check or install WSL2 Ubuntu (run in an elevated native PowerShell outside sandbox)
wsl --status
wsl --install -d Ubuntu-24.04

# Optional: Inside WSL2 Ubuntu, install Linux C++20 build toolchain
sudo apt update && sudo apt install -y build-essential cmake ninja-build git pkg-config libsqlite3-dev
```

---

## 7. Readiness Conclusion

- **Native Windows (MSVC + CUDA 13.3 + RTX 4050):** **READY** — all required compilers, CMake, Ninja, Git, CUDA Toolkit, NVML headers/libs, and GPU drivers are present.
- **Next Step:** Awaiting your approval to proceed to **Phase 1 — Foundation** (setting up the CMake C++20 project structure, core runtime, logging, config loader, CLI parser, and basic tests).
