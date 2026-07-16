cmake_minimum_required(VERSION 3.15)
project(mx44 C)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK4 REQUIRED gtk4)
pkg_check_modules(ALSA alsa)          # optional — not available on macOS
pkg_check_modules(JACK REQUIRED jack)

if(NOT CMAKE_INSTALL_PREFIX)
    set(CMAKE_INSTALL_PREFIX /usr/local)
endif()

# Default to the source data/ dir so the binary can run from the build tree.
# Override for packaged/installed builds:
#   cmake -DDATADIR=/usr/local/share/Mx44/ ..
set(DATADIR "${CMAKE_SOURCE_DIR}/data/" CACHE PATH "Runtime data directory")

add_executable(mx44
    src/interface2.c
    src/mx44.c
    src/stateio.c
    src/cmdline_opts.c
    src/main.c
)

target_compile_options(mx44 PRIVATE
    -O2 -Wall -Wformat -Wformat-security
    -fstack-protector-strong
    -D_FORTIFY_SOURCE=2
    -fPIE
)
target_link_options(mx44 PRIVATE -pie)
target_compile_definitions(mx44 PRIVATE DATADIR="${DATADIR}" _REENTRANT)

option(GUI_ONLY "Build without JACK (GUI testing only)" OFF)
if(GUI_ONLY)
    target_compile_definitions(mx44 PRIVATE GUI_ONLY)
    message(STATUS "GUI_ONLY mode: JACK audio disabled")
endif()

if(ALSA_FOUND)
    target_compile_definitions(mx44 PRIVATE HAVE_ALSA)
endif()

target_include_directories(mx44 PRIVATE
    ${GTK4_INCLUDE_DIRS}
    ${JACK_INCLUDE_DIRS}
    $<$<BOOL:${ALSA_FOUND}>:${ALSA_INCLUDE_DIRS}>
)

target_link_directories(mx44 PRIVATE
    ${GTK4_LIBRARY_DIRS}
    ${JACK_LIBRARY_DIRS}
    $<$<BOOL:${ALSA_FOUND}>:${ALSA_LIBRARY_DIRS}>
)

target_link_libraries(mx44
    ${GTK4_LIBRARIES}
    ${JACK_LIBRARIES}
    $<$<BOOL:${ALSA_FOUND}>:${ALSA_LIBRARIES}>
    m
)

install(TARGETS mx44 DESTINATION bin)
install(FILES
    data/mx44patch
    DESTINATION share/Mx44
)
