cmake_minimum_required(VERSION 3.21)
project(Painter VERSION 1.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

qt_add_executable(Painter WIN32
    src/main.cpp
    src/MainWindow.cpp
    src/MainWindow.h
    src/PaintCanvas.cpp
    src/PaintCanvas.h
    src/Pipeline.cpp
    src/Pipeline.h
)

target_compile_definitions(Painter PRIVATE PAINTER_VERSION="${PROJECT_VERSION}")
target_link_libraries(Painter PRIVATE Qt6::Widgets)
if(WIN32)
    target_link_libraries(Painter PRIVATE user32)
endif()
