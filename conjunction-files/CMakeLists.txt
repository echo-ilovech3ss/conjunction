cmake_minimum_required(VERSION 3.16)
project(conjunction-files LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml DBus)
find_package(KF6KIO REQUIRED)
find_package(ZLIB REQUIRED)

qt_standard_project_setup()

# Everything but main(), shared with the tests.
add_library(conjunction-files-core STATIC
    src/files_theme.h
    src/navigation_history.h
    src/file_item.cpp
    src/files_model.cpp
    src/sidebar_model.cpp
    src/column_model.cpp
    src/tabs_model.cpp
    src/windows_drives.cpp
    src/batch_rename.cpp
    src/file_operations.cpp
    src/archive_inspector.cpp
    src/image_metadata.cpp
    src/quicklook_service.cpp
)

target_link_libraries(conjunction-files-core PUBLIC
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    KF6::KIOCore
    KF6::KIOGui
    KF6::KIOFileWidgets
    PRIVATE
    ZLIB::ZLIB
)

target_include_directories(conjunction-files-core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

add_executable(conjunction-files src/main.cpp)
target_link_libraries(conjunction-files PRIVATE conjunction-files-core Qt6::Quick Qt6::Qml)

install(TARGETS conjunction-files DESTINATION bin)
install(DIRECTORY qml/ DESTINATION share/conjunction/files)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6Test QUIET)
    if(TARGET Qt6::Test)
        foreach(test files_core files_window)
            add_executable(test-${test} tests/test_${test}.cpp)
            target_link_libraries(test-${test} PRIVATE conjunction-files-core Qt6::Test Qt6::Quick Qt6::Qml)
            add_test(NAME ${test} COMMAND test-${test})
            set_tests_properties(${test} PROPERTIES TIMEOUT 120 ENVIRONMENT
                "LC_ALL=C.UTF-8;QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
        endforeach()
        target_compile_definitions(test-files_window PRIVATE
            QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml"
            DESIGN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../conjunction-design/qml")
    endif()
endif()
