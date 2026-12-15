kcoreaddons_add_plugin(conjunctionmotion SOURCES
    motion_effect.cpp
    motion_effect.h
    motion_geometry.h
    INSTALL_NAMESPACE "kwin/effects/plugins"
)

target_link_libraries(conjunctionmotion PRIVATE
    KWin::kwin
    KF6::CoreAddons
    KF6::ConfigCore
    Qt6::DBus
    Qt6::Gui
)

if(BUILD_TESTING)
    add_executable(motion_geometry_test motion_geometry_test.cpp)
    target_link_libraries(motion_geometry_test PRIVATE Qt6::Core)
    add_test(NAME motion_geometry COMMAND motion_geometry_test)
endif()
