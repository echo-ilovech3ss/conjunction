kcoreaddons_add_plugin(conjunctionglass SOURCES
    liquidglass_effect.cpp
    liquidglass_effect.h
    glass_protocol.cpp
    glass_protocol.h
    INSTALL_NAMESPACE "kwin/effects/plugins"
)

target_link_libraries(conjunctionglass PRIVATE
    KWin::kwin
    KF6::CoreAddons
    KF6::ConfigCore
    Qt6::DBus
    Qt6::OpenGL
    epoxy::epoxy
)

include(../../protocols/GlassProtocol.cmake)
conjunction_glass_protocol(conjunctionglass server)
# Existing Wayland resources can receive requests after KWin deletes the
# effect. Their inert callbacks must remain mapped until client destruction.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(conjunctionglass PRIVATE "LINKER:-z,nodelete")
endif()

if(BUILD_TESTING)
    add_executable(glass_state_test glass_state_test.cpp)
    target_link_libraries(glass_state_test PRIVATE KWin::kwin Qt6::DBus PkgConfig::Wayland)
    add_test(NAME glass_state COMMAND glass_state_test)
endif()
