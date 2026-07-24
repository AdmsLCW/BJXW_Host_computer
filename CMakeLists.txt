cmake_minimum_required(VERSION 3.16)
project(HistRamTool LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets SerialPort)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets SerialPort)

include(FetchContent)
FetchContent_Declare(
    QXlsx
    GIT_REPOSITORY https://github.com/QtExcel/QXlsx.git
    GIT_TAG v1.5.1.1
    SOURCE_SUBDIR QXlsx
)
FetchContent_MakeAvailable(QXlsx)

add_executable(HistRamTool
    main.cpp
    mainwindow.h
    mainwindow.cpp
)

if(APPLE)
    set_target_properties(HistRamTool PROPERTIES MACOSX_BUNDLE TRUE)
endif()

target_link_libraries(HistRamTool PRIVATE
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::SerialPort
    QXlsx::QXlsx
)
