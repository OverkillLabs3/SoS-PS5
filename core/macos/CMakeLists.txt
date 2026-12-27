# The macOS side: libaps5mac.prx, which the libraries in core/libs link for what macOS does differently, and sos-mac,
# which loads the relinked game. See README.md.
set(NID_DIR ${CMAKE_SOURCE_DIR}/core/libs/nid)
set(MIMALLOC_DIR ${CMAKE_SOURCE_DIR}/3rdparty/mimalloc)
enable_language(C)

add_library(aps5mac SHARED
        ${CMAKE_CURRENT_SOURCE_DIR}/src/AddressSpace.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/CrashReport.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/GuestImages.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/HostExports.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/HostHeap.cpp
        ${MIMALLOC_DIR}/src/static.c
        ${CMAKE_CURRENT_SOURCE_DIR}/src/Threads.cpp
        ${CMAKE_CURRENT_SOURCE_DIR}/src/WriteWatch.cpp
        ${NID_DIR}/src/ExportExclusions.cpp
        ${NID_DIR}/src/NidCompute.cpp
        ${NID_DIR}/src/NidResolver.cpp
        ${NID_DIR}/src/Sha1.cpp
)
target_include_directories(aps5mac PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(aps5mac PRIVATE ${CMAKE_SOURCE_DIR}/core/libs ${NID_DIR}/include ${MIMALLOC_DIR}/include)
set_source_files_properties(${MIMALLOC_DIR}/src/static.c PROPERTIES COMPILE_DEFINITIONS "MI_BUILD_RELEASE" COMPILE_OPTIONS "-fvisibility=hidden")
set_target_properties(aps5mac PROPERTIES
        PREFIX "lib"
        SUFFIX .prx
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/core/libs/libs
        BUILD_WITH_INSTALL_RPATH ON
        INSTALL_NAME_DIR "@rpath"
)

add_executable(sos-mac ${CMAKE_CURRENT_SOURCE_DIR}/src/Main.cpp)
target_link_libraries(sos-mac PRIVATE aps5mac)
set_target_properties(sos-mac PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/core/macos
        BUILD_WITH_INSTALL_RPATH ON
        INSTALL_RPATH "@executable_path/libs;@executable_path/../libs/libs"
)
