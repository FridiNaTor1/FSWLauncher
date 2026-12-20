cmake_minimum_required(VERSION 3.22)
# downloaded archives keep the extraction time as their files' time (CMake 3.24+; 3.22 has no such option)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
# FSWLauncher: native ports of Full Spectrum Warrior (and later Ten Hammers) plus their launcher.
# The repository contains no game content; the launcher installs the data from the owner's own disc image.
project(FSWLauncher VERSION 0.1.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()
# The game was written for a signed char and separate multiply/add steps (the R5900 FPU rounds each one).
if(NOT MSVC)
  add_compile_options(-fsigned-char -ffp-contract=off)
endif()

option(FSW_BUILD_LAUNCHER "Build the launcher" ON)
option(FSW_BUILD_GAME "Build the Full Spectrum Warrior runtime" ON)
option(FSW_BUILD_TOOLS "Build the developer tools (archive/format dumpers)" ON)
option(FSW_BUILD_TESTS "Build the unit tests" ON)

# Release identity (RELEASING.md): the version is the project() version above, the only place it is written. The
# launcher, the game, the Vita VPK (APP_VER) and the Android APK (versionName / versionCode) all take it from there, and
# a release tag must be v<that version>. CI fills in the commit and the UTC build date; FSW_RELEASE_BUILD marks the
# published packages (the launcher's update check runs only in them).
set(FSW_BUILD_COMMIT "" CACHE STRING "The commit the build is made from (short hash; set by CI)")
set(FSW_BUILD_DATE "" CACHE STRING "UTC build date, YYYY-MM-DDTHH:MM:SSZ (set by CI)")
option(FSW_RELEASE_BUILD "A published release package (the launcher checks GitHub releases for updates)" OFF)

if(APPLE)
  # As on Windows, allow room on the main thread for level loading and the test fixtures.
  add_link_options("$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:LINKER:-stack_size,0x1000000>")
endif()

if(ANDROID)
  include(cmake/android.cmake)
endif()

if(FSW_BUILD_TESTS)
  enable_testing()
endif()

# engine/   code shared by FSW and (later) Ten Hammers: platform layer, file system, BOLT archives, formats, renderer
# fsw/      the Full Spectrum Warrior runtime (game code ported from SLES-531.14)
# launcher/ install-from-disc, settings, game start
# tools/    developer tools (dumpers, route recorder, comparison scripts)
foreach(dir engine fsw launcher tools)
  if(VITA AND dir STREQUAL "launcher")
    continue()
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/CMakeLists.txt")
    add_subdirectory(${dir})
  endif()
endforeach()

if(MINGW)
  foreach(app fsw fsw-launcher)
    if(TARGET ${app})
      target_sources(${app} PRIVATE cmake/windows.rc)
      target_include_directories(${app} PRIVATE cmake)
      target_link_libraries(${app} PRIVATE shell32 ole32 uuid)
    endif()
  endforeach()
  if(TARGET fsw)
    target_link_options(fsw PRIVATE -Wl,--stack,16777216)
  endif()
endif()

if(FSW_WINDOWS_DEPS)
  set(runtime "$ENV{FSW_MINGW_ROOT}/x86_64-w64-mingw32/bin")
  foreach(dll libc++.dll libunwind.dll)
    configure_file("${runtime}/${dll}" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${dll}" COPYONLY)
  endforeach()
  foreach(dll SDL2.dll avcodec-61.dll avformat-61.dll avutil-59.dll swscale-8.dll swresample-5.dll)
    configure_file("${FSW_WINDOWS_DEPS}/bin/${dll}" "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/${dll}" COPYONLY)
  endforeach()
endif()
