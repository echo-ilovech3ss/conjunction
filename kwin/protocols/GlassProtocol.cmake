# The compositor and the shell are separate CMake projects.
find_package(PkgConfig REQUIRED)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
enable_language(C)
set(GLASS_PROTOCOL_XML "${CMAKE_CURRENT_LIST_DIR}/conjunction-glass-v1.xml")
function(conjunction_glass_protocol target side)
    pkg_check_modules(Wayland REQUIRED IMPORTED_TARGET wayland-${side})
    set(output "${CMAKE_CURRENT_BINARY_DIR}/conjunction-glass-v1")
    add_custom_command(
        OUTPUT "${output}.h" "${output}.c"
        COMMAND "${WAYLAND_SCANNER}" ${side}-header "${GLASS_PROTOCOL_XML}" "${output}.h"
        COMMAND "${WAYLAND_SCANNER}" private-code "${GLASS_PROTOCOL_XML}" "${output}.c"
        DEPENDS "${GLASS_PROTOCOL_XML}"
        VERBATIM)
    target_sources(${target} PRIVATE "${output}.h" "${output}.c")
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(${target} PRIVATE PkgConfig::Wayland)
endfunction()
