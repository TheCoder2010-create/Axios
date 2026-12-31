# Contributing to AXIOS

1. Follow C++20 RAII and smart-pointer ownership conventions.
2. Keep hardware, inference, memory, storage, scheduler, and UI modules decoupled via interfaces.
3. Add GoogleTest unit tests in `tests/unit/` for every new feature and failure path.
4. Run `ctest --test-dir build/win-debug --output-on-failure` before opening a PR.
