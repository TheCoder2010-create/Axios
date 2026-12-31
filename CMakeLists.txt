cmake_minimum_required(VERSION 3.24)

project(
    axios
    VERSION 0.1.0
    DESCRIPTION "AXIOS — Intelligent Local AI Runtime & Infrastructure"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(AXIOS_BUILD_TESTS "Build AXIOS unit and integration tests" ON)
option(AXIOS_ENABLE_CUDA "Enable NVIDIA CUDA / NVML support" ON)
option(AXIOS_CUDA_ALL_ARCHS "Build CUDA kernels for all NVIDIA GPU series (Turing/Ampere/Ada/Hopper/Blackwell)" ON)
option(AXIOS_BUILD_GUI "Build Qt 6 QML desktop GUI (axios-gui) when Qt 6 is available" ON)

# Compiler warning flags & C++20 for AXIOS targets
add_library(axios_compiler_flags INTERFACE)
target_compile_features(axios_compiler_flags INTERFACE cxx_std_20)
if(MSVC)
    target_compile_options(axios_compiler_flags INTERFACE /W4 /utf-8 /EHsc)
    target_compile_definitions(axios_compiler_flags INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(axios_compiler_flags INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Pinned third-party dependencies via FetchContent
include(FetchContent)

FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
    GIT_SHALLOW    TRUE
)

FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG        v1.15.0
    GIT_SHALLOW    TRUE
)

FetchContent_Declare(
    sqlite3_amalgamation
    GIT_REPOSITORY https://github.com/azadkuh/sqlite-amalgamation.git
    GIT_TAG        15d0ff10ebc7e7225eced1de84bb52137000899b
    GIT_SHALLOW    TRUE
)
FetchContent_Declare(
    ftxui
    GIT_REPOSITORY https://github.com/ArthurSonzogni/FTXUI.git
    GIT_TAG        v5.0.0
    GIT_SHALLOW    TRUE
)
set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(nlohmann_json spdlog sqlite3_amalgamation ftxui)

# Optional CUDA detection for llama.cpp GPU acceleration
set(AXIOS_CUDA_ACTIVE OFF)
if(AXIOS_ENABLE_CUDA)
    find_package(CUDAToolkit QUIET)
    if(CUDAToolkit_FOUND)
        set(AXIOS_CUDA_ACTIVE ON)
        if(AXIOS_CUDA_ALL_ARCHS)
            # Turing (75: GTX 16xx/RTX 20xx), Ampere (80/86/87: A100/RTX 30xx/Orin),
            # Ada (89: RTX 40xx), Hopper (90: H100/H200), Blackwell (100/120: B100/RTX 50xx)
            set(CMAKE_CUDA_ARCHITECTURES "75;80;86;89;90;100;120" CACHE STRING "Target CUDA architectures" FORCE)
        elseif(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
            set(CMAKE_CUDA_ARCHITECTURES "89" CACHE STRING "Target CUDA architectures" FORCE)
        endif()
        set(GGML_CUDA ON CACHE BOOL "" FORCE)
        message(STATUS "AXIOS: CUDA Toolkit ${CUDAToolkit_VERSION} found — enabling GGML_CUDA (arch: ${CMAKE_CUDA_ARCHITECTURES})")
    else()
        set(GGML_CUDA OFF CACHE BOOL "" FORCE)
        message(STATUS "AXIOS: CUDA Toolkit not found — building CPU-only inference")
    endif()
else()
    set(GGML_CUDA OFF CACHE BOOL "" FORCE)
endif()

set(GGML_CCACHE OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_COMMON OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(LLAMA_CURL OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    llama_cpp
    GIT_REPOSITORY https://github.com/ggml-org/llama.cpp.git
    GIT_TAG        v1.2.0
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(llama_cpp)

# Hardware monitoring library
add_library(axios_hardware STATIC
    src/hardware/system_monitor.cpp
    src/hardware/nvidia_monitor.cpp
    src/hardware/hardware_monitor.cpp
)

target_include_directories(axios_hardware
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(axios_hardware
    PUBLIC
        axios_compiler_flags
    PRIVATE
        $<$<BOOL:${UNIX}>:${CMAKE_DL_LIBS}>
)

# Core library
add_library(axios_core STATIC
    src/core/version.cpp
    src/core/error.cpp
    src/core/logging.cpp
    src/core/config.cpp
    src/core/runtime.cpp
    src/core/cli.cpp
)

target_include_directories(axios_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated/include>
)

target_link_libraries(axios_core
    PUBLIC
        axios_compiler_flags
        axios_hardware
        nlohmann_json::nlohmann_json
        spdlog::spdlog
)

# Generate version header
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/include/axios/core/version_generated.hpp.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/include/axios/core/version_generated.hpp
    @ONLY
)

# Inference library
add_library(axios_inference STATIC
    src/inference/inference_types.cpp
    backends/llama_cpp/llama_backend.cpp
)

target_include_directories(axios_inference
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/backends>
)

target_link_libraries(axios_inference
    PUBLIC
        axios_core
    PRIVATE
        llama
)

if(AXIOS_CUDA_ACTIVE)
    target_compile_definitions(axios_core PUBLIC AXIOS_CUDA_ENABLED=1)
endif()

# Memory management library
add_library(axios_memory STATIC
    src/memory/memory_manager.cpp
)

target_include_directories(axios_memory
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(axios_memory
    PUBLIC
        axios_core
        axios_hardware
)

# Model management library
add_library(axios_models STATIC
    src/models/model_manager.cpp
)

target_include_directories(axios_models
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(axios_models
    PUBLIC
        axios_core
        axios_hardware
        axios_inference
        axios_memory
)

# Resource-aware scheduler library
add_library(axios_scheduler STATIC
    src/scheduler/scheduler.cpp
)

target_include_directories(axios_scheduler
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(axios_scheduler
    PUBLIC
        axios_core
        axios_hardware
        axios_memory
)

# Persistent AI memory / SQLite storage library
add_library(axios_storage STATIC
    src/storage/embedding.cpp
    src/storage/memory_store.cpp
)

target_include_directories(axios_storage
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${sqlite3_amalgamation_SOURCE_DIR}
)

target_link_libraries(axios_storage
    PUBLIC
        axios_core
        nlohmann_json::nlohmann_json
    PRIVATE
        SQLite3
)

# Terminal UI dashboard library (depends only on axios_core + Runtime API)
add_library(axios_terminal STATIC
    src/terminal/dashboard.cpp
)

target_include_directories(axios_terminal
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(axios_terminal
    PUBLIC
        axios_core
        ftxui::screen
    PRIVATE
        ftxui::dom
        ftxui::component
)

# Runtime API facade library (bridges core + subsystems for CLI, TUI, and future Desktop UI)
add_library(axios_runtime_api STATIC
    src/core/runtime_api.cpp
)

target_include_directories(axios_runtime_api
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(axios_runtime_api
    PUBLIC
        axios_core
        axios_hardware
        axios_inference
        axios_memory
        axios_models
        axios_scheduler
        axios_storage
)

# Main executable
add_executable(axios
    src/main.cpp
)

target_link_libraries(axios
    PRIVATE
        axios_core
        axios_inference
        axios_memory
        axios_models
        axios_scheduler
        axios_storage
        axios_terminal
        axios_runtime_api
)

# Reproducible inference benchmark suite executable
add_executable(axios_bench
    benchmarks/inference_benchmark.cpp
)

target_link_libraries(axios_bench
    PRIVATE
        axios_core
        axios_hardware
        axios_inference
        axios_memory
)

# Optional Qt 6 QML Desktop GUI (axios-gui)
if(AXIOS_BUILD_GUI)
    find_package(Qt6 6.5 COMPONENTS Core Gui Qml Quick QuickControls2 QUIET)
    if(Qt6_FOUND)
        message(STATUS "AXIOS: Qt ${Qt6_VERSION} found — enabling axios-gui")
        add_subdirectory(gui)
    else()
        message(STATUS "AXIOS: Qt 6 SDK not found — skipping axios-gui (set CMAKE_PREFIX_PATH to Qt6 root to enable)")
    endif()
endif()

# Tests
if(AXIOS_BUILD_TESTS)
    enable_testing()
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG        v1.15.2
        GIT_SHALLOW    TRUE
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    add_executable(axios_unit_tests
        tests/unit/test_error.cpp
        tests/unit/test_config.cpp
        tests/unit/test_logging.cpp
        tests/unit/test_runtime.cpp
        tests/unit/test_cli.cpp
        tests/unit/test_hardware.cpp
        tests/unit/test_inference.cpp
        tests/unit/test_memory.cpp
        tests/unit/test_models.cpp
        tests/unit/test_scheduler.cpp
        tests/unit/test_storage.cpp
        tests/unit/test_terminal.cpp
    )

    target_link_libraries(axios_unit_tests
        PRIVATE
            axios_core
            axios_inference
            axios_memory
            axios_models
            axios_scheduler
            axios_storage
            axios_terminal
            axios_runtime_api
            GTest::gtest_main
    )

    include(GoogleTest)
    gtest_discover_tests(axios_unit_tests)
endif()
