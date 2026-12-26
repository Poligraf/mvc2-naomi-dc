# Points find_package(SDL2) at the device's own libSDL2 (2.0.7) and the 2.0.7 headers.
set(_inc "$ENV{PDX_SDL207_INC}")
if(NOT _inc)
    set(_inc "/opt/pandorydx/ports/.cache/inc207/SDL2")
endif()
set(_lib "/opt/pandorydx/libraries_from_pandoradx/libSDL2-2.0.so.0")
if(NOT TARGET SDL2::SDL2)
    add_library(SDL2::SDL2 SHARED IMPORTED)
    set_target_properties(SDL2::SDL2 PROPERTIES IMPORTED_LOCATION "${_lib}" INTERFACE_INCLUDE_DIRECTORIES "${_inc}"
        IMPORTED_NO_SONAME OFF)
    add_library(SDL2::SDL2main INTERFACE IMPORTED)
endif()
set(SDL2_FOUND TRUE)
