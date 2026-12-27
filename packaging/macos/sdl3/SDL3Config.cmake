# SDL 3 for the launcher, from the library that goes into the package: -DSOS_SDL3_LIBRARY=<libSDL3.0.dylib, x86_64>
# -DSOS_SDL3_INCLUDE=<folder with SDL3/SDL.h of the same version>.
add_library(SDL3::SDL3 SHARED IMPORTED)
set_target_properties(SDL3::SDL3 PROPERTIES IMPORTED_LOCATION "${SOS_SDL3_LIBRARY}" INTERFACE_INCLUDE_DIRECTORIES "${SOS_SDL3_INCLUDE}")
