if(VITA)
  set_source_files_properties(platform/iso9660.cpp media/vag.cpp assets/vfs.cpp PROPERTIES COMPILE_DEFINITIONS "_POSIX_C_SOURCE=200809L")
endif()
add_library(fsw_engine STATIC
  version.cpp
  platform/iso9660.cpp
  platform/xdvdfs.cpp
  assets/vfs.cpp
  assets/overrides.cpp
  assets/languages.cpp
  assets/trace.cpp
  bolt/bolt.cpp
  bolt/mmifile.cpp
  interface/crc.cpp
  interface/location_table.cpp
  audio/mixer.cpp
  audio/wav.cpp
  media/ipu.cpp
  media/ipustream.cpp
  media/vag.cpp
  media/pss.cpp
  media/mpeg2video_ffmpeg.cpp
  media/bink.cpp
  mmi/audio.cpp
  mmi/controller.cpp
  mmi/system.cpp
  mmi/trig.cpp
  import/ps2/texture.cpp
  import/ps2/layer.cpp
  import/ps2/gs_memory.cpp
  import/ps2/gs_state.cpp
  import/ps2/mesh_records.cpp
  import/ps2/shadow_records.cpp
  import/ps2/sound.cpp
  scene/scene_math.cpp
  scene/viewport.cpp
  scene/light_manager.cpp
  scene/material.cpp
  scene/scene.cpp
  scene/anim.cpp
  scene/mesh_shading.cpp
  scene/pass_state.cpp
  scene/shadow_volume.cpp
  scene/xb_shader.cpp
  render/draw_state.cpp
  render/frame_layout.cpp
  render/display_list.cpp
  render/display_remap.cpp
  render/draw2d.cpp
  render/fs_effects.cpp
  interface/font.cpp
  zero/input.cpp
  zero/zero_time.cpp
  platform/input_frame.cpp
)
if(VITA)
  target_sources(fsw_engine PRIVATE platform/gxm_display.cpp platform/gxm_resources.cpp platform/gxm_renderer.cpp)
  set_source_files_properties(platform/gxm_display.cpp platform/gxm_resources.cpp platform/gxm_renderer.cpp
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
  target_link_libraries(fsw_engine PRIVATE SceGxm_stub SceDisplay_stub SceSysmem_stub SceCommonDialog_stub)
endif()
target_include_directories(fsw_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# Native asset packages (notes/ASSETS.md): zlib for compressed chunks where the target has it (not the Vita, which
# keeps its own data layout); the writer is desktop / tool code.
if(NOT VITA)
  find_package(ZLIB REQUIRED)
  target_sources(fsw_engine PRIVATE assets/writer.cpp)
  target_link_libraries(fsw_engine PUBLIC ZLIB::ZLIB)
  target_compile_definitions(fsw_engine PRIVATE FSW_ASSETS_ZLIB=1)
endif()
target_compile_definitions(fsw_engine PUBLIC FSW_VERSION_STRING="${PROJECT_VERSION}")
# (only version.cpp sees the commit, date and release flag: a new commit rebuilds one file)
if(FSW_RELEASE_BUILD)
  set(fsw_release_build 1)
else()
  set(fsw_release_build 0)
endif()
set_property(SOURCE version.cpp APPEND PROPERTY COMPILE_DEFINITIONS FSW_BUILD_COMMIT="${FSW_BUILD_COMMIT}"
             FSW_BUILD_DATE="${FSW_BUILD_DATE}" FSW_RELEASE_BUILD=${fsw_release_build})
if(NOT MSVC)
  set_source_files_properties(audio/mixer.cpp audio/wav.cpp bolt/bolt.cpp bolt/mmifile.cpp interface/crc.cpp interface/location_table.cpp
    media/ipu.cpp media/ipustream.cpp media/vag.cpp media/pss.cpp media/mpeg2video_ffmpeg.cpp
    mmi/audio.cpp mmi/controller.cpp mmi/system.cpp mmi/trig.cpp
    import/ps2/texture.cpp import/ps2/layer.cpp import/ps2/gs_memory.cpp import/ps2/gs_state.cpp import/ps2/mesh_records.cpp import/ps2/shadow_records.cpp import/ps2/sound.cpp
    scene/anim.cpp scene/scene_math.cpp scene/viewport.cpp scene/light_manager.cpp scene/material.cpp scene/scene.cpp
    scene/mesh_shading.cpp scene/pass_state.cpp scene/shadow_volume.cpp scene/xb_shader.cpp render/draw_state.cpp
    render/frame_layout.cpp render/display_list.cpp render/display_remap.cpp render/draw2d.cpp render/fs_effects.cpp interface/font.cpp
    zero/input.cpp zero/zero_time.cpp platform/input_frame.cpp assets/vfs.cpp assets/overrides.cpp assets/languages.cpp assets/trace.cpp assets/writer.cpp
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
endif()

if(VITA)
  set_property(SOURCE scene/scene.cpp scene/anim.cpp scene/scene_math.cpp scene/light_manager.cpp
    scene/xb_shader.cpp scene/pass_state.cpp render/display_list.cpp platform/gxm_renderer.cpp
    APPEND PROPERTY COMPILE_OPTIONS "$<$<CONFIG:Release>:-O3>")
endif()

# PSS movie video: FFmpeg's libavcodec (mpeg2video decoder + parser only; demuxing and colour conversion are ours).
# The system library for now; a minimal bundled build can replace it behind media/mpeg2video.h. Without it the
# engine builds and PSS video decoding reports "no backend".
option(FSW_WITH_FFMPEG "Decode PSS and Bink movies with FFmpeg's libavcodec" ON)
if(ANDROID)
  target_link_libraries(fsw_engine PRIVATE fsw_android_media)
  target_compile_definitions(fsw_engine PRIVATE FSW_HAVE_FFMPEG=1 FSW_HAVE_BINK=1)
elseif(FSW_WITH_FFMPEG)
  find_package(PkgConfig QUIET)
  if(PKG_CONFIG_FOUND)
    pkg_check_modules(FSW_AVCODEC IMPORTED_TARGET libavcodec libavutil)
    pkg_check_modules(FSW_BINK IMPORTED_TARGET GLOBAL libavformat libavcodec libavutil libswscale libswresample)
    if(FSW_BINK_FOUND)
      target_link_libraries(fsw_engine PRIVATE PkgConfig::FSW_BINK)
      target_compile_definitions(fsw_engine PRIVATE FSW_HAVE_BINK=1)
    endif()
  endif()
  if(MINGW AND NOT FSW_BINK_FOUND)
    message(FATAL_ERROR "Missing Windows FFmpeg libraries. Run tools/windows/deps.sh first.")
  endif()
  if(FSW_AVCODEC_FOUND)
    target_link_libraries(fsw_engine PRIVATE PkgConfig::FSW_AVCODEC)
    target_compile_definitions(fsw_engine PRIVATE FSW_HAVE_FFMPEG=1)
    message(STATUS "PSS video: libavcodec ${FSW_AVCODEC_libavcodec_VERSION}")
  else()
    message(STATUS "PSS video: libavcodec not found, PSS video decoding disabled")
  endif()
endif()

if(FSW_BUILD_TESTS)
  # The original's PS2 data path as CPU code (VIF1, the VU1 mesh programs, PS2SkinMesh, the full-screen effect passes
  # with GS arithmetic): a test-only reference the native import, shading and effects are checked against. Nothing
  # of it is linked into the game.
  add_library(fsw_ps2_reference STATIC tests/reference/vif.cpp tests/reference/vu1mesh.cpp tests/reference/vu1dual.cpp
    tests/reference/skin.cpp tests/reference/mesh_compare.cpp tests/reference/fx_cpu.cpp)
  target_include_directories(fsw_ps2_reference PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tests)
  target_link_libraries(fsw_ps2_reference PUBLIC fsw_engine)
  if(NOT MSVC)
    target_compile_options(fsw_ps2_reference PRIVATE -Wall -Wextra)
  endif()

  add_executable(xdvdfs_tests tests/xdvdfs_tests.cpp)
  target_link_libraries(xdvdfs_tests PRIVATE fsw_engine)
  add_test(NAME xdvdfs_tests COMMAND xdvdfs_tests)
  if(NOT VITA)
    add_executable(assets_tests tests/assets_tests.cpp)
    target_link_libraries(assets_tests PRIVATE fsw_engine)
    if(NOT MSVC)
      target_compile_options(assets_tests PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME assets_tests COMMAND assets_tests)
  endif()
  add_executable(determinism_trace tests/determinism_trace.cpp)
  target_link_libraries(determinism_trace PRIVATE fsw_engine)
  add_test(NAME determinism_trace COMMAND determinism_trace)

  add_executable(engine_tests tests/engine_tests.cpp)
  target_link_libraries(engine_tests PRIVATE fsw_engine)
  add_test(NAME engine_tests COMMAND engine_tests)

  # BOLT archives: synthetic archives always; `--data` reads every member of the real archives in FSW_TEST_INSTALL
  # (skipped, exit 77, when it is not set).
  add_executable(bolt_tests tests/bolt_tests.cpp)
  target_link_libraries(bolt_tests PRIVATE fsw_engine)
  if(NOT MSVC)
    target_compile_options(bolt_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME bolt_tests COMMAND bolt_tests)
  add_test(NAME bolt_data_tests COMMAND bolt_tests --data)

  # GS memory model and MMI::TEXTURE (synthetic data)
  add_executable(texture_tests tests/texture_tests.cpp)
  target_link_libraries(texture_tests PRIVATE fsw_engine)
  if(NOT MSVC)
    target_compile_options(texture_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME texture_tests COMMAND texture_tests)

  # renderer core pure parts (GS state translation, frame layout, display list, LAYER, Font, 2D mapping)
  add_executable(render_tests tests/render_tests.cpp)
  target_link_libraries(render_tests PRIVATE fsw_engine fsw_ps2_reference)
  if(NOT MSVC)
    target_compile_options(render_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME render_tests COMMAND render_tests)

  # the 3D scene's pure parts (viewport, materials, bucket sort, lights, vu1dualfsw / vu1lightmapfsw)
  add_executable(scene_tests tests/scene_tests.cpp)
  target_link_libraries(scene_tests PRIVATE fsw_engine fsw_ps2_reference)
  if(NOT MSVC)
    target_compile_options(scene_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME scene_tests COMMAND scene_tests)

  # skinned meshes and animation (PS2SkinMesh, trig, tracks, pose, ZeroSkinMesh bones)
  add_executable(skin_tests tests/skin_tests.cpp)
  target_link_libraries(skin_tests PRIVATE fsw_engine fsw_ps2_reference)
  if(NOT MSVC)
    target_compile_options(skin_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME skin_tests COMMAND skin_tests)
  set_tests_properties(bolt_data_tests PROPERTIES SKIP_RETURN_CODE 77)

  # Media (IPU, VAG, PSS, LNG tables, CRCs): synthetic data always; `--data` decodes every IPU frame and audio
  # member of BOLT/MMIVIDEF.BLT, every PSS and all LNG files of FSW_TEST_INSTALL (exit 77 when not set).
  add_executable(media_tests tests/media_tests.cpp)
  target_link_libraries(media_tests PRIVATE fsw_engine)
  if(NOT MSVC)
    target_compile_options(media_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME media_tests COMMAND media_tests)
  add_test(NAME ps2_usa_media_data_tests COMMAND media_tests --usa)
  set_tests_properties(ps2_usa_media_data_tests PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME media_data_tests COMMAND media_tests --data)
  set_tests_properties(media_data_tests PROPERTIES SKIP_RETURN_CODE 77)

  # Sound: the native mixer (against the SPU2 reference model in tools/spu2-ref), the PS2 sound importer, the MMI
  # voice layer, WAV files (synthetic data).
  add_executable(audio_tests tests/audio_tests.cpp)
  target_link_libraries(audio_tests PRIVATE fsw_engine fsw_spu2_ref)
  if(NOT MSVC)
    target_compile_options(audio_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME audio_tests COMMAND audio_tests)
endif()

# The runtime's platform layer (engine/platform): SDL2 window / pads / audio, the native Vulkan display, the debug
# overlay (Dear ImGui core, drawn by the display), logging and frame pacing. Only for the game runtime.
if(FSW_BUILD_GAME AND NOT VITA)
  if(NOT TARGET SDL2::SDL2)
    find_package(SDL2 2.24 CONFIG REQUIRED)
  endif()
  find_package(Vulkan REQUIRED)
  find_program(FSW_GLSLC glslc REQUIRED)
  set(fsw_tp ${PROJECT_SOURCE_DIR}/third_party)
  set(fsw_platform_gen ${CMAKE_BINARY_DIR}/generated/platform)
  file(MAKE_DIRECTORY ${fsw_platform_gen})
  set(fsw_shader_incs "")
  foreach(shader overlay.vert overlay.frag gs.vert gs.frag mesh.vert remap.vert remap.frag fx.vert fx.frag fx_pc.frag fx_blur.frag)
    set(out ${fsw_platform_gen}/${shader}.inc)
    add_custom_command(OUTPUT ${out}
      COMMAND ${FSW_GLSLC} -O -mfmt=num -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/${shader}
      DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/${shader} VERBATIM)
    list(APPEND fsw_shader_incs ${out})
  endforeach()
  # fx.frag with a multisampled depth (MSAA)
  add_custom_command(OUTPUT ${fsw_platform_gen}/fx_ms.frag.inc
    COMMAND ${FSW_GLSLC} -O -mfmt=num -DFSW_MS_DEPTH -o ${fsw_platform_gen}/fx_ms.frag.inc
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/fx.frag
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/fx.frag VERBATIM)
  list(APPEND fsw_shader_incs ${fsw_platform_gen}/fx_ms.frag.inc)
  # gs.frag at more than one sample: alpha to coverage
  add_custom_command(OUTPUT ${fsw_platform_gen}/gs_ms.frag.inc
    COMMAND ${FSW_GLSLC} -O -mfmt=num -DFSW_MSAA -o ${fsw_platform_gen}/gs_ms.frag.inc
            ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/gs.frag
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/gs.frag VERBATIM)
  list(APPEND fsw_shader_incs ${fsw_platform_gen}/gs_ms.frag.inc)
  set(fsw_gcdb_header ${fsw_platform_gen}/embedded_gamecontrollerdb.h)
  add_custom_command(OUTPUT ${fsw_gcdb_header}
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${fsw_tp}/gamecontrollerdb/gamecontrollerdb.txt -DOUTPUT=${fsw_gcdb_header}
            -DSYMBOL=fsw_gamecontrollerdb -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${fsw_tp}/gamecontrollerdb/gamecontrollerdb.txt ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
  set(fsw_menu_assets "")
  foreach(name keyboard xbox playstation nintendo steamdeck steamcontroller steamcontroller2026 vita)
    set(source ${PROJECT_SOURCE_DIR}/launcher/assets/prompts/prompts_${name}.png)
    set(header ${fsw_platform_gen}/embedded_prompts_${name}.h)
    add_custom_command(OUTPUT ${header}
      COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DOUTPUT=${header} -DSYMBOL=fsw_prompts_${name}
              -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
      DEPENDS ${source} ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
    list(APPEND fsw_menu_assets ${header})
  endforeach()
  # the app icon for the game window (tools/brand/render.py)
  set(source ${PROJECT_SOURCE_DIR}/dist/linux/icons/hicolor/128x128/apps/fsw-launcher.png)
  set(header ${fsw_platform_gen}/embedded_app_icon.h)
  add_custom_command(OUTPUT ${header}
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DOUTPUT=${header} -DSYMBOL=fsw_app_icon
            -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${source} ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
  list(APPEND fsw_menu_assets ${header})
  foreach(name AtkinsonHyperlegible-Regular BlackOpsOne-Regular)
    string(REPLACE "-" "_" symbol ${name})
    set(source ${PROJECT_SOURCE_DIR}/launcher/assets/fonts/${name}.ttf)
    set(header ${fsw_platform_gen}/embedded_${symbol}.h)
    add_custom_command(OUTPUT ${header}
      COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DOUTPUT=${header} -DSYMBOL=fsw_${symbol}
              -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
      DEPENDS ${source} ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
    list(APPEND fsw_menu_assets ${header})
  endforeach()

  add_library(fsw_imgui_core STATIC ${fsw_tp}/imgui/imgui.cpp ${fsw_tp}/imgui/imgui_draw.cpp
    ${fsw_tp}/imgui/imgui_tables.cpp ${fsw_tp}/imgui/imgui_widgets.cpp platform/stb_write_impl.cpp)
  target_include_directories(fsw_imgui_core SYSTEM PUBLIC ${fsw_tp}/imgui ${fsw_tp}/stb)
  target_compile_definitions(fsw_imgui_core PUBLIC IMGUI_DEFINE_MATH_OPERATORS)
  if(NOT MSVC)
    target_compile_options(fsw_imgui_core PRIVATE -w)
  endif()

  add_library(fsw_platform STATIC
    platform/log.cpp platform/window.cpp platform/vk_display.cpp platform/pad.cpp platform/touch_input.cpp platform/audio.cpp platform/voice_io.cpp
    platform/debug_overlay.cpp platform/vk_gs.cpp platform/prompt_atlas.cpp platform/open_url.cpp ${fsw_shader_incs} ${fsw_gcdb_header}
    ${fsw_menu_assets})
  if(ANDROID)
    target_sources(fsw_platform PRIVATE ${PROJECT_SOURCE_DIR}/android/multicast.cpp
                                ${PROJECT_SOURCE_DIR}/android/display_rate.cpp
                                ${PROJECT_SOURCE_DIR}/android/open_link.cpp)
  endif()
  target_include_directories(fsw_platform PRIVATE ${fsw_platform_gen})
  target_link_libraries(fsw_platform PUBLIC fsw_engine fsw_imgui_core SDL2::SDL2 Vulkan::Vulkan)
  if(MINGW)
    target_link_libraries(fsw_platform PUBLIC SDL2::SDL2main winmm)
  endif()
  if(FSW_BUILD_TESTS)
    add_executable(platform_input_tests tests/platform_input_tests.cpp)
    target_link_libraries(platform_input_tests PRIVATE fsw_platform)
    add_test(NAME platform_input_tests COMMAND platform_input_tests
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/steam_gamepad_info.ini)
  endif()
  if(NOT MSVC)
    target_compile_options(fsw_platform PRIVATE -Wall -Wextra)
    # (Vulkan structs are written `T x{VK_STRUCTURE_TYPE_...}`: the rest zero on purpose)
    set_source_files_properties(platform/vk_display.cpp platform/vk_gs.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
    # (stb_image's implementation)
    set_source_files_properties(platform/prompt_atlas.cpp PROPERTIES COMPILE_OPTIONS "-w")
  endif()
endif()
