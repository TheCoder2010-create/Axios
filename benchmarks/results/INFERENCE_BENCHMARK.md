# AXIOS Inference Performance Benchmark

**Runtime:** AXIOS v0.1.0 (Windows, MSVC 1944, Debug, CUDA: enabled)
**OS:** Windows (x64)
**CPU:** Intel(R) Core(TM) 5 210H (12 logical cores)
**System RAM:** 15979 MiB total (3649 MiB available at start)
**GPU:** NVIDIA GeForce RTX 4050 Laptop GPU (6141 MiB VRAM, Driver 621.01)
**Model:** (none provided)

## Execution Status

Incomplete: No full-weight `.gguf` model file was supplied (and AXIOS does not download models without explicit user permission). Place a local GGUF model in `models/` and pass its path to `axios_bench.exe <model.gguf>` to run Configurations A–D.

## Benchmark Results

_No benchmark repetitions were executed._

## Reproducing

```powershell
.\build\win-debug\axios_bench.exe path\to\model.gguf
```
