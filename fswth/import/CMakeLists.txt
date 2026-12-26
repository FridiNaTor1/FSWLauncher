# Readers for Ten Hammers' own files (the Xbox build's level paks, main.tex, fonts, text...): plain data in, the
# engine's platform-neutral structures out. No game code in here.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(corrections "${PROJECT_SOURCE_DIR}/fswth/data/simulation/levels.tsc")
if(VITA)
  set(corrections)  # its levels are prepared on another machine
endif()
set(embed "${PROJECT_SOURCE_DIR}/tools/th-simulation/embed.py")
add_custom_command(OUTPUT corrections_data.cpp
  COMMAND Python3::Interpreter -B "${embed}" corrections_data.cpp ${corrections}
  DEPENDS "${embed}" "${PROJECT_SOURCE_DIR}/tools/collision-patch/embed.py" ${corrections} VERBATIM)
add_library(fswth_import STATIC
  wld.cpp
  canonical.cpp
  simulation.cpp
  corrections.cpp
  level_corrections.cpp
  scene_corrections.cpp
  level_rules.cpp
  level_pictures.cpp
  level_light.cpp
  ps2wld.cpp
  compact.cpp
  ps2disc.cpp
  ps2sound.cpp
  uifont.cpp
  text.cpp
  menu.cpp
  menu_pages.cpp
  mesh.cpp
  gpu_texture.cpp
  gpu_mesh.cpp
  ../prepared/level.cpp
  ../prepared/sounds.cpp
  ../prepared/writer.cpp
  world.cpp
  level.cpp
  scene.cpp
  animation.cpp
  leveldata.cpp
  collision.cpp
  triangle_tree.cpp
  sound.cpp
  cinematic.cpp
  campaign.cpp
  menuanim.cpp
  content_number.cpp
  ${CMAKE_CURRENT_BINARY_DIR}/corrections_data.cpp
)
target_include_directories(fswth_import PUBLIC ${PROJECT_SOURCE_DIR}/fswth)
target_link_libraries(fswth_import PUBLIC fsw_engine)
if(NOT VITA)  # (its levels are unpacked by the launcher)
  find_package(ZLIB REQUIRED)
  target_link_libraries(fswth_import PRIVATE ZLIB::ZLIB)
endif()
if(VITA)
  target_compile_definitions(fswth_import PRIVATE _POSIX_C_SOURCE=200809L)  # strnlen
endif()
if(NOT MSVC)
  target_compile_options(fswth_import PRIVATE -Wall -Wextra $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-invalid-offsetof>)
endif()

if(FSW_BUILD_TESTS)
  # Synthetic files always; --data reads every file of FSW_TEST_TH_INSTALL (exit 77 when it is not set).
  add_executable(th_import_tests ../tests/import_tests.cpp ../tests/mesh_tests.cpp ../tests/level_tests.cpp
    ../tests/animation_tests.cpp ../tests/leveldata_tests.cpp ../tests/scene_tests.cpp ../tests/prepared_tests.cpp)
  target_link_libraries(th_import_tests PRIVATE fswth_import ZLIB::ZLIB)
  if(NOT MSVC)
    target_compile_options(th_import_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME th_import_tests COMMAND th_import_tests)
  add_test(NAME th_import_data COMMAND th_import_tests --data)
  add_test(NAME th_import_copies COMMAND th_import_tests --copies)
  set_tests_properties(th_import_data th_import_copies PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
endif()
