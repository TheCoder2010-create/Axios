qt_standard_project_setup()

set(CMAKE_AUTOMOC ON)

qt_add_executable(axios-gui
    include/axios_gui/backend_bridge.hpp
    src/backend_bridge.cpp
    src/main.cpp
)

qt_add_qml_module(axios-gui
    URI AxiosGui
    VERSION 1.0
    QML_FILES
        qml/Main.qml
)

target_include_directories(axios-gui
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/include
)

target_link_libraries(axios-gui
    PRIVATE
        axios_core
        axios_runtime_api
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
)
