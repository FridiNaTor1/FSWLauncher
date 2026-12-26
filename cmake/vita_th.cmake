# Ten Hammers as an application of its own on the PS Vita (included by fswth/CMakeLists.txt). Its programs are compiled
# ahead: tools/vita/th-shaders.py.
include("${VITASDK}/share/vita.cmake")
add_executable(fswth runtime/main.cpp runtime/vita_main.cpp)
if(FSW_RELEASE_BUILD)
  target_sources(fswth PRIVATE ${PROJECT_SOURCE_DIR}/engine/dev_switch_off.cpp)
endif()
target_link_libraries(fswth PRIVATE fswth_game fsw_network SceDisplay_stub SceGxm_stub SceVideodec_stub SceSysmodule_stub
  SceNet_stub SceNetCtl_stub SceNetAdhocMatching_stub SceAppUtil_stub SceCommonDialog_stub SceCtrl_stub ScePower_stub
  SceTouch_stub SceAudio_stub SceAudioIn_stub SceAppMgr_stub
  # libstdc++ looks for pthread's weak names to know that there are threads: all of them, gc-sections trims
  stdc++ -Wl,--whole-archive pthread -Wl,--no-whole-archive)
target_link_options(fswth PRIVATE
  -Wl,--defsym=__sce_headroom=0x10000,--gc-sections,--undefined=sceUserMainThreadStackSize,--undefined=getentropy)
set_target_properties(fswth PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
include(${PROJECT_SOURCE_DIR}/cmake/vita_open_files.cmake)
fsw_vita_open_files(fswth)

set(art "${PROJECT_SOURCE_DIR}/tools/vita")
set(pictures "${art}/livearea-th")  # tools/brand/render.py
vita_create_self(eboot-th.bin fswth STRIPPED)
# The extended memory budget, and no touch pointer on PS TV (as cmake/vita.cmake)
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12 -d ATTRIBUTE=0x10008000")
set(version "")
foreach(part ${PROJECT_VERSION_MAJOR} ${PROJECT_VERSION_MINOR})
  math(EXPR part "${part} % 100")
  string(LENGTH "${part}" n)
  if(n EQUAL 1)
    set(part "0${part}")
  endif()
  list(APPEND version ${part})
endforeach()
list(JOIN version "." version)
vita_create_vpk(${FSW_VITA_TH_ID}.vpk ${FSW_VITA_TH_ID} eboot-th.bin NAME "Full Spectrum Warrior: Ten Hammers" VERSION "${version}"
  FILE "${CMAKE_CURRENT_SOURCE_DIR}/libraries/graphic/graphicxb/gxm/programs.fswp" programs.fswp
  FILE "${pictures}/icon0.png" sce_sys/icon0.png
  FILE "${pictures}/bg.png" sce_sys/livearea/contents/bg.png
  FILE "${pictures}/startup.png" sce_sys/livearea/contents/startup.png
  FILE "${art}/template.xml" sce_sys/livearea/contents/template.xml
  FILE "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md" THIRD_PARTY_NOTICES.md
  FILE "${PROJECT_SOURCE_DIR}/licenses/Opus.txt" licenses/Opus.txt
  FILE "${PROJECT_SOURCE_DIR}/licenses/OpenSSL.txt" licenses/OpenSSL.txt
  # the fonts of fswth/data/fonts
  FILE "${PROJECT_SOURCE_DIR}/licenses/OFL-SofiaSans.txt" licenses/OFL-SofiaSans.txt
  FILE "${PROJECT_SOURCE_DIR}/licenses/OFL-SourceSans3.txt" licenses/OFL-SourceSans3.txt
  FILE "${PROJECT_SOURCE_DIR}/licenses/GUST-FONT-LICENSE.txt" licenses/GUST-FONT-LICENSE.txt
  FILE "${PROJECT_SOURCE_DIR}/licenses/OFL-NotoSans.txt" licenses/OFL-NotoSans.txt)
