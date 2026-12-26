set_source_files_properties(main/wld.cpp game/ai_cellmap.cpp import/ps2/scene_pak.cpp
  PROPERTIES COMPILE_DEFINITIONS "_POSIX_C_SOURCE=200809L")
include("${VITASDK}/share/vita.cmake")
set(prompt_png "${PROJECT_SOURCE_DIR}/launcher/assets/prompts/prompts_playstation.png")
set(prompt_header "${CMAKE_CURRENT_BINARY_DIR}/embedded_prompts_playstation.h")
add_custom_command(OUTPUT "${prompt_header}"
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${prompt_png} -DOUTPUT=${prompt_header} -DSYMBOL=fsw_prompts_playstation
          -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS "${prompt_png}" ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
set(vita_prompt_header "${CMAKE_CURRENT_BINARY_DIR}/embedded_prompts_vita.h")
add_custom_command(OUTPUT "${vita_prompt_header}"
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${PROJECT_SOURCE_DIR}/launcher/assets/prompts/prompts_vita.png
          -DOUTPUT=${vita_prompt_header} -DSYMBOL=fsw_prompts_vita -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS "${PROJECT_SOURCE_DIR}/launcher/assets/prompts/prompts_vita.png" ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
  VERBATIM)
add_executable(fsw runtime/vita_main.cpp runtime/vita_start_film.cpp "${PROJECT_SOURCE_DIR}/engine/platform/prompt_atlas.cpp" "${prompt_header}"
  "${vita_prompt_header}")
target_include_directories(fsw PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(fsw SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/third_party/stb")
include("${PROJECT_SOURCE_DIR}/cmake/vita_pack.cmake")
fsw_vita_pack_version(fsw)
target_link_libraries(fsw_game_core PRIVATE SceVideodec_stub SceSysmodule_stub
  SceNet_stub SceNetCtl_stub SceNetAdhocMatching_stub SceAppUtil_stub SceCommonDialog_stub)
target_sources(fsw PRIVATE "${PROJECT_SOURCE_DIR}/engine/platform/vita_platform.cpp"
  "${PROJECT_SOURCE_DIR}/engine/platform/open_url.cpp"
  "${PROJECT_SOURCE_DIR}/engine/platform/vita_voice.cpp")
target_link_libraries(fsw PRIVATE SceCtrl_stub ScePower_stub SceTouch_stub SceAudio_stub SceAudioIn_stub SceAppMgr_stub SceCommonDialog_stub)
# libstdc++ tests weak pthread_cancel to enable threads. Pull in the weak
# condition-variable and once references too, then let gc-sections trim.
target_link_libraries(fsw PRIVATE fsw_game fsw_intro fsw_engine stdc++ -Wl,--whole-archive pthread -Wl,--no-whole-archive)
target_link_options(fsw PRIVATE -Wl,--defsym=__sce_headroom=0x10000,--gc-sections,--undefined=sceUserMainThreadStackSize,--undefined=getentropy)
target_compile_options(fsw PRIVATE -Wall -Wextra)

set_target_properties(fsw PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
set(art "${PROJECT_SOURCE_DIR}/tools/vita")
set(assets "${CMAKE_CURRENT_BINARY_DIR}")
# LiveArea art: tools/vita/livearea/ (the star bubble; the wallpaper with the Powered by WarriorSpy lock-up, made by
# tools/brand/render.py) unless a picture is given here (any size / format, converted by livearea.py)
set(FSW_VITA_ICON "" CACHE FILEPATH "LiveArea bubble picture (128 x 128 after conversion)")
set(FSW_VITA_BG "" CACHE FILEPATH "LiveArea background picture (840 x 500 after conversion)")
set(FSW_VITA_STARTUP "" CACHE FILEPATH "LiveArea start gate picture (280 x 158 after conversion)")
set(livearea_inputs "")
foreach(picture FSW_VITA_ICON FSW_VITA_BG FSW_VITA_STARTUP)
  if(${picture})
    list(APPEND livearea_inputs "${${picture}}")
  endif()
endforeach()
add_custom_command(OUTPUT icon0.png bg.png startup.png
  COMMAND Python3::Interpreter -B "${art}/livearea.py" --icon "${FSW_VITA_ICON}" --bg "${FSW_VITA_BG}"
          --startup "${FSW_VITA_STARTUP}"
  DEPENDS "${art}/livearea.py" ${livearea_inputs} "${art}/livearea/icon0.png" "${art}/livearea/bg.png"
          "${art}/livearea/startup.png" VERBATIM)
vita_create_self(eboot.bin fsw STRIPPED)
include("${PROJECT_SOURCE_DIR}/cmake/vita_shaders.cmake")
add_custom_target(check_vita_shaders
  COMMAND "${CMAKE_COMMAND}" -P "${PROJECT_SOURCE_DIR}/cmake/vita_shaders.cmake" VERBATIM)
add_dependencies(fsw check_vita_shaders)
# Request the extended user-memory budget explicitly (older vita-mksfoex releases default ATTRIBUTE2 to 0, so the
# budget would depend on the tool version; Vita3K does not enforce it) and turn off PS TV's emulated touch pointer
# (PS TV uses the controller's real L2 / R2 / L3 / R3).
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12 -d ATTRIBUTE=0x10008000")
# APP_VER is "MM.mm" (vita-mksfoex): the project version's major and minor (the patch number is in the game's own
# version string)
math(EXPR vita_major "${PROJECT_VERSION_MAJOR} % 100")
math(EXPR vita_minor "${PROJECT_VERSION_MINOR} % 100")
string(LENGTH "${vita_major}" n)
if(n EQUAL 1)
  set(vita_major "0${vita_major}")
endif()
string(LENGTH "${vita_minor}" n)
if(n EQUAL 1)
  set(vita_minor "0${vita_minor}")
endif()
# The satellite pictures of the menus and the loading screens, ready for this screen (notes/MAPS.md): made here from the
# pack of the other platforms, by a program for the computer that builds
find_program(FSW_HOST_CXX NAMES c++ g++ clang++ NO_CMAKE_FIND_ROOT_PATH REQUIRED DOC "C++ compiler of the computer that builds")
set(map_tool "${CMAKE_CURRENT_BINARY_DIR}/map_pack${CMAKE_HOST_EXECUTABLE_SUFFIX}")
set(map_pack "${PROJECT_SOURCE_DIR}/fsw/data/maps/maps.pack")
add_custom_command(OUTPUT "${map_tool}"
  COMMAND "${FSW_HOST_CXX}" -std=c++20 -O2 -pthread "-I${PROJECT_SOURCE_DIR}/engine" "-I${PROJECT_SOURCE_DIR}/fsw"
          "-I${PROJECT_SOURCE_DIR}/third_party/stb" "${art}/map_pack.cpp" -o "${map_tool}"
  DEPENDS "${art}/map_pack.cpp" "${PROJECT_SOURCE_DIR}/fsw/ui/map_pictures.cpp" "${PROJECT_SOURCE_DIR}/fsw/ui/map_pictures.h"
          "${PROJECT_SOURCE_DIR}/engine/platform/texture_blocks.h" "${PROJECT_SOURCE_DIR}/engine/platform/vita_formats.h" VERBATIM)
add_custom_command(OUTPUT vita-maps.pack
  COMMAND "${map_tool}" "${map_pack}" vita-maps.pack DEPENDS "${map_tool}" "${map_pack}" VERBATIM)
vita_create_vpk(FSWPORT01.vpk FSWPORT01 eboot.bin NAME "Full Spectrum Warrior" VERSION "${vita_major}.${vita_minor}"
  ${shader_files}
  FILE "${assets}/icon0.png" sce_sys/icon0.png
  FILE "${assets}/bg.png" sce_sys/livearea/contents/bg.png
  FILE "${assets}/startup.png" sce_sys/livearea/contents/startup.png
  FILE "${art}/template.xml" sce_sys/livearea/contents/template.xml
  FILE "${CMAKE_CURRENT_BINARY_DIR}/vita-maps.pack" maps.pack
  # the bundled fonts' notices (main/sharp_fonts.h)
  FILE "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" THIRD_PARTY_NOTICES.md
  FILE "${PROJECT_SOURCE_DIR}/licenses/OCR-A.txt" licenses/OCR-A.txt
  FILE "${PROJECT_SOURCE_DIR}/licenses/Opus.txt" licenses/Opus.txt
  FILE "${PROJECT_SOURCE_DIR}/licenses/OpenSSL.txt" licenses/OpenSSL.txt
  FILE "${PROJECT_SOURCE_DIR}/licenses/OFL-NotoSans.txt" licenses/OFL-NotoSans.txt
  FILE "${PROJECT_SOURCE_DIR}/licenses/OFL-NotoSansCJK.txt" licenses/OFL-NotoSansCJK.txt)
