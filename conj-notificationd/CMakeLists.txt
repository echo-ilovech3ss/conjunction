cmake_minimum_required(VERSION 3.16)
project(conj-notificationd LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core DBus Gui)

qt_standard_project_setup()

set(SOURCES
    src/main.cpp
    src/notification_manager.cpp
    tests/test_notificationd.cpp
)

set(HEADERS
    src/notification_manager.h
)

add_executable(conj-notificationd
    ${SOURCES}
    ${HEADERS}
)

target_link_libraries(conj-notificationd PRIVATE
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
)

target_include_directories(conj-notificationd PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Standalone test binary
add_executable(test-conj-notificationd
    tests/test_notificationd.cpp
    src/notification_manager.cpp
)

target_compile_definitions(test-conj-notificationd PRIVATE TEST_STANDALONE_MAIN)

target_link_libraries(test-conj-notificationd PRIVATE
    Qt6::Core
    Qt6::DBus
    Qt6::Gui
)

target_include_directories(test-conj-notificationd PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

install(TARGETS conj-notificationd DESTINATION bin)

include(CTest)
if(BUILD_TESTING)
    add_test(NAME notification_manager COMMAND test-conj-notificationd)
    set_tests_properties(notification_manager PROPERTIES TIMEOUT 10)
    find_program(DBUS_RUN_SESSION dbus-run-session)
    if(DBUS_RUN_SESSION)
        find_package(Qt6 REQUIRED COMPONENTS Test)
        add_executable(test-notification-bus tests/test_notification_bus.cpp)
        target_link_libraries(test-notification-bus PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
        add_dependencies(test-notification-bus conj-notificationd)
        add_test(NAME notification_bus COMMAND "${DBUS_RUN_SESSION}" --
                 "${CMAKE_COMMAND}" -E env "NOTIFICATION_DAEMON=$<TARGET_FILE:conj-notificationd>"
                 "$<TARGET_FILE:test-notification-bus>")
        set_tests_properties(notification_bus PROPERTIES TIMEOUT 18)
    endif()
endif()
