# The SPU2 voice model (ADPCM voices, Gaussian interpolation, ADSR, key on / off, end flags, core routing), written
# from the documented hardware by the audio task. It used to drive the runtime's sound; the native mixer
# (engine/audio/mixer) replaced it, and it stays as a reference for engine/tests/audio_tests only.
add_library(fsw_spu2_ref STATIC spu2.cpp)
target_include_directories(fsw_spu2_ref PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(fsw_spu2_ref PUBLIC fsw_engine)
if(NOT MSVC)
  target_compile_options(fsw_spu2_ref PRIVATE -Wall -Wextra)
endif()
