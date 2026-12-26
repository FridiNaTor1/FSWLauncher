# Source directories and per-ABI libcrypto are prepared by android/build.py.
set(FSW_BUILD_LAUNCHER OFF)
set(FSW_BUILD_TOOLS OFF)
set(FSW_BUILD_TESTS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(SDL_SENSOR OFF CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL_SHARED ON CACHE BOOL "" FORCE)
set(XZ_NLS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
add_subdirectory("${FSW_SDL}" sdl EXCLUDE_FROM_ALL)
target_compile_options(SDL2 PRIVATE "-fmacro-prefix-map=${FSW_SDL}/=")  # no folders of the build machine in the library
add_subdirectory("${FSW_XZ}" xz EXCLUDE_FROM_ALL)
target_include_directories(liblzma INTERFACE "$<BUILD_INTERFACE:${FSW_XZ}/src/liblzma/api>")
add_library(LibLZMA::LibLZMA ALIAS liblzma)
add_library(OpenSSL::Crypto STATIC IMPORTED)
set_target_properties(OpenSSL::Crypto PROPERTIES
  IMPORTED_LOCATION "${FSW_CRYPTO}/libcrypto.a"
  INTERFACE_INCLUDE_DIRECTORIES "${FSW_CRYPTO}/include;${FSW_OPENSSL}/include")

add_library(fsw_android_media INTERFACE)
target_include_directories(fsw_android_media SYSTEM INTERFACE "${FSW_MEDIA}/include")
foreach(component avformat avcodec swscale swresample avutil)
  add_library(fsw_${component} SHARED IMPORTED)
  set_target_properties(fsw_${component} PROPERTIES IMPORTED_LOCATION "${FSW_MEDIA}/lib/lib${component}.so")
  target_link_libraries(fsw_android_media INTERFACE fsw_${component})
endforeach()
