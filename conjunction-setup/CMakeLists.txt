cmake_minimum_required(VERSION 3.16)
project(conjunction-setup LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml DBus Widgets)

qt_standard_project_setup()

add_executable(conjunction-setup
    src/main.cpp
    src/setup_backend.cpp
    src/setup_backend.h
    src/network_model.cpp
    src/network_model.h
    src/driver_installer.cpp
    src/driver_installer.h
    src/app_installer.cpp
    src/app_installer.h
)

target_link_libraries(conjunction-setup PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::DBus
    Qt6::Widgets
)

target_include_directories(conjunction-setup PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

install(TARGETS conjunction-setup DESTINATION bin)
install(DIRECTORY qml/ DESTINATION share/conjunction/setup)
