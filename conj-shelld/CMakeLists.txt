cmake_minimum_required(VERSION 3.16)
project(conj-shelld LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Quick Qml DBus Concurrent)
find_package(LayerShellQt QUIET)

qt_standard_project_setup()

add_executable(conj-shelld
    src/main.cpp
    src/shell_state.cpp
    src/menu_registrar.cpp
    src/window_manager.cpp
    src/spotlight_engine.cpp
    src/spotlight_instant.cpp
)

target_link_libraries(conj-shelld PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Quick
    Qt6::Qml
    Qt6::DBus
    Qt6::Concurrent
)

if(LayerShellQt_FOUND)
    target_link_libraries(conj-shelld PRIVATE LayerShellQt::Interface)
    target_compile_definitions(conj-shelld PRIVATE HAVE_LAYERSHELLQT=1)
    find_package(KWayland QUIET)
    find_package(Qt6WaylandClient QUIET)
    if(TARGET Plasma::KWaylandClient AND TARGET Qt6::WaylandClient)
        include(../kwin/protocols/GlassProtocol.cmake)
        conjunction_glass_protocol(conj-shelld client)
        target_link_libraries(conj-shelld PRIVATE Qt6::WaylandClient Plasma::KWaylandClient)
        target_compile_definitions(conj-shelld PRIVATE HAVE_WAYLAND_GLASS=1)
    endif()
endif()

target_include_directories(conj-shelld PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

install(TARGETS conj-shelld DESTINATION bin)
install(DIRECTORY qml/ DESTINATION share/conjunction/shell)
install(FILES ../data/icons/conjunction-mark.svg DESTINATION share/conjunction/icons)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6QuickTest QUIET)
    if(TARGET Qt6::QuickTest)
        add_executable(test-dock tests/dock_test.cpp)
        target_link_libraries(test-dock PRIVATE Qt6::QuickTest Qt6::Quick)
        target_compile_definitions(test-dock PRIVATE QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
        add_test(NAME dock_interaction COMMAND test-dock -import "${CMAKE_CURRENT_SOURCE_DIR}/../conjunction-design/qml")
        set_tests_properties(dock_interaction PROPERTIES TIMEOUT 20 ENVIRONMENT
            "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
    endif()
    find_program(DBUS_RUN_SESSION dbus-run-session)
    find_package(Qt6Test QUIET)
    if(DBUS_RUN_SESSION AND TARGET Qt6::Test)
        add_executable(test-panel-bus tests/test_panel_bus.cpp)
        target_link_libraries(test-panel-bus PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
        add_dependencies(test-panel-bus conj-shelld)
        add_test(NAME panel_bus COMMAND "${DBUS_RUN_SESSION}"
            "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/tests/session-bus.conf" --
            "${CMAKE_COMMAND}" -E env "SHELL_DAEMON=$<TARGET_FILE:conj-shelld>"
            "$<TARGET_FILE:test-panel-bus>")
        set_tests_properties(panel_bus PROPERTIES TIMEOUT 18
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/..")
    endif()

    # Quick Search on the real ShellState. With no bus to talk to, nothing these tests
    # do can lock, suspend or restart the PC they run on.
    if(TARGET Qt6::Test)
        set(NO_BUS "DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent;DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent")
        add_library(spotlight-under-test STATIC
            src/shell_state.cpp src/menu_registrar.cpp src/window_manager.cpp
            src/spotlight_engine.cpp src/spotlight_instant.cpp)
        target_include_directories(spotlight-under-test PUBLIC src)
        target_link_libraries(spotlight-under-test PUBLIC Qt6::Core Qt6::Gui Qt6::Quick Qt6::DBus Qt6::Concurrent)
        add_executable(test-spotlight tests/test_spotlight.cpp)
        target_link_libraries(test-spotlight PRIVATE spotlight-under-test Qt6::Test)
        add_test(NAME spotlight_engine COMMAND test-spotlight)
        set_tests_properties(spotlight_engine PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen;${NO_BUS}")
        if(TARGET Qt6::QuickTest)
            add_executable(test-spotlight-ui tests/spotlight_ui_test.cpp)
            target_link_libraries(test-spotlight-ui PRIVATE spotlight-under-test Qt6::QuickTest)
            add_test(NAME spotlight_panel COMMAND test-spotlight-ui
                -input "${CMAKE_CURRENT_SOURCE_DIR}/tests/SpotlightPanel.qml"
                -import "${CMAKE_CURRENT_SOURCE_DIR}/../conjunction-design/qml")
            set_tests_properties(spotlight_panel PROPERTIES TIMEOUT 40 ENVIRONMENT
                "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1;${NO_BUS}")
        endif()
    endif()
endif()
