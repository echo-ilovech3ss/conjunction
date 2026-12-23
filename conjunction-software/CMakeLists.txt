cmake_minimum_required(VERSION 3.16)
project(conjunction-software LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Network)

add_executable(conjunction-software
    src/main.cpp
    src/software_backend.h
    src/software_backend.cpp
)

target_link_libraries(conjunction-software PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Network
)

install(TARGETS conjunction-software DESTINATION bin)
install(DIRECTORY qml/ DESTINATION share/conjunction/software)
