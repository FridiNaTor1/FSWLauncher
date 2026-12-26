if(VITA)
  set_source_files_properties(platform/iso9660.cpp media/vag.cpp assets/vfs.cpp PROPERTIES COMPILE_DEFINITIONS "_POSIX_C_SOURCE=200809L")
endif()
add_library(fsw_engine STATIC
  platform/touch_buttons.cpp
  version.cpp
  dev_switch.cpp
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
  media/ps2movie.cpp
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
  import/ps2/mma.cpp
  import/xbox/texture.cpp
  import/xbox/xact.cpp
  import/xbox/light_tree.cpp
  prepared/container.cpp
  scene/scene_math.cpp
  scene/viewport.cpp
  scene/light_manager.cpp
  scene/material.cpp
  scene/rigid_layout.cpp
  scene/occlusion.cpp
  scene/scene.cpp
  scene/anim.cpp
  scene/mesh_shading.cpp
  scene/pass_state.cpp
  scene/shadow_floor.cpp
  scene/shadow_volume.cpp
  scene/xb_shader.cpp
  render/draw_state.cpp
  render/gpu.cpp
  render/gpu_blend.cpp
  render/frame_layout.cpp
  render/mesh_cull.cpp
  render/quad_cutout.cpp
  render/display_list.cpp
  render/display_remap.cpp
  render/draw2d.cpp
  render/fs_effects.cpp
  interface/font.cpp
  interface/asian_font.cpp interface/outline_font.cpp
  zero/input.cpp
  zero/zero_time.cpp
  platform/input_frame.cpp
  platform/key_names.cpp
  platform/typing.cpp
  platform/discord_link.cpp
)
if(VITA)
  target_sources(fsw_engine PRIVATE platform/gxm_display.cpp platform/gxm_resources.cpp platform/gxm_renderer.cpp
    platform/vita_file_bytes.cpp)
  set_source_files_properties(platform/gxm_display.cpp platform/gxm_resources.cpp platform/gxm_renderer.cpp
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
  target_link_libraries(fsw_engine PRIVATE SceGxm_stub SceDisplay_stub SceSysmem_stub SceCommonDialog_stub)
  # For Ten Hammers (the first game's program has its own parts of it): the devices behind window.h, pad.h and audio.h,
  # and the renderer behind render/gpu.h.
  set(fsw_platform_gen ${CMAKE_BINARY_DIR}/generated/platform)
  file(MAKE_DIRECTORY ${fsw_platform_gen})
  set(fsw_prompt_headers "")
  foreach(name playstation vita)
    set(source ${PROJECT_SOURCE_DIR}/launcher/assets/prompts/prompts_${name}.png)
    set(header ${fsw_platform_gen}/embedded_prompts_${name}.h)
    add_custom_command(OUTPUT ${header}
      COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DOUTPUT=${header} -DSYMBOL=fsw_prompts_${name}
              -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
      DEPENDS ${source} ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
    list(APPEND fsw_prompt_headers ${header})
  endforeach()
  add_library(fsw_platform STATIC EXCLUDE_FROM_ALL platform/log.cpp platform/fatal.cpp platform/prompt_atlas.cpp platform/gxm_gpu.cpp
    platform/vita_devices.cpp platform/vita_platform.cpp platform/vita_voice.cpp platform/open_url.cpp ${fsw_prompt_headers})
  target_include_directories(fsw_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/platform/vita PRIVATE ${fsw_platform_gen})
  target_include_directories(fsw_platform SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
  target_compile_options(fsw_platform PRIVATE -Wall -Wextra)
  target_link_libraries(fsw_platform PUBLIC fsw_engine SceGxm_stub SceDisplay_stub SceSysmem_stub SceCtrl_stub
    ScePower_stub SceTouch_stub SceAudio_stub SceAudioIn_stub SceAppMgr_stub SceAppUtil_stub SceCommonDialog_stub)
  include(intro/film.cmake)
endif()
target_include_directories(fsw_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# Native asset packages (notes/ASSETS.md): zlib for compressed chunks where the target has it (not the Vita, which
# keeps its own data layout); the writer is desktop / tool code.
if(NOT VITA)
  find_package(ZLIB REQUIRED)
  target_sources(fsw_engine PRIVATE assets/writer.cpp prepared/bank.cpp render/behind_walls.cpp)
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
    media/ipu.cpp media/ipustream.cpp media/vag.cpp media/pss.cpp media/ps2movie.cpp media/mpeg2video_ffmpeg.cpp
    mmi/audio.cpp mmi/controller.cpp mmi/system.cpp mmi/trig.cpp
    import/ps2/texture.cpp import/ps2/layer.cpp import/ps2/gs_memory.cpp import/ps2/gs_state.cpp import/ps2/mesh_records.cpp import/ps2/shadow_records.cpp import/ps2/sound.cpp import/ps2/mma.cpp import/xbox/texture.cpp import/xbox/xact.cpp import/xbox/light_tree.cpp
    scene/anim.cpp scene/scene_math.cpp scene/viewport.cpp scene/light_manager.cpp scene/material.cpp scene/rigid_layout.cpp scene/occlusion.cpp scene/scene.cpp
    scene/mesh_shading.cpp scene/pass_state.cpp scene/shadow_floor.cpp scene/shadow_volume.cpp scene/xb_shader.cpp render/draw_state.cpp
    render/frame_layout.cpp render/mesh_cull.cpp render/display_list.cpp render/display_remap.cpp render/draw2d.cpp render/fs_effects.cpp interface/font.cpp interface/asian_font.cpp interface/outline_font.cpp
    zero/input.cpp zero/zero_time.cpp platform/input_frame.cpp platform/key_names.cpp assets/vfs.cpp assets/overrides.cpp assets/languages.cpp assets/trace.cpp assets/writer.cpp prepared/container.cpp prepared/bank.cpp
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
endif()

if(VITA)
  set_property(SOURCE scene/scene.cpp scene/occlusion.cpp scene/anim.cpp scene/scene_math.cpp scene/light_manager.cpp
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
  # The SPU2 voice model (ADPCM voices, Gaussian interpolation, ADSR, key on / off, end flags, core routing), written from
  # the documented hardware: what audio_tests checks the native mixer against.
  add_library(fsw_spu2_ref STATIC tests/reference/spu2.cpp)
  target_include_directories(fsw_spu2_ref PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tests/reference)
  target_link_libraries(fsw_spu2_ref PUBLIC fsw_engine)
  if(NOT MSVC)
    target_compile_options(fsw_ps2_reference PRIVATE -Wall -Wextra)
    target_compile_options(fsw_spu2_ref PRIVATE -Wall -Wextra)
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
  add_executable(occlusion_tests tests/occlusion_tests.cpp)
  target_link_libraries(occlusion_tests PRIVATE fsw_engine)
  if(NOT MSVC)
    target_compile_options(occlusion_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME occlusion_tests COMMAND occlusion_tests)
  add_executable(shadow_tests tests/shadow_tests.cpp)
  target_link_libraries(shadow_tests PRIVATE fsw_engine)
  if(NOT MSVC)
    target_compile_options(shadow_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME shadow_tests COMMAND shadow_tests)
  add_executable(rigid_layout_tests tests/rigid_layout_tests.cpp)
  target_link_libraries(rigid_layout_tests PRIVATE fsw_engine)
  add_test(NAME rigid_layout_tests COMMAND rigid_layout_tests)
  add_executable(blend_tests tests/blend_tests.cpp)
  target_link_libraries(blend_tests PRIVATE fsw_engine)
  add_test(NAME blend_tests COMMAND blend_tests)
  add_executable(settings_ini_tests tests/settings_ini_tests.cpp)
  target_link_libraries(settings_ini_tests PRIVATE fsw_engine)
  add_test(NAME settings_ini_tests COMMAND settings_ini_tests)
  add_executable(vita_open_files_tests tests/vita_open_files_tests.cpp)
  target_link_libraries(vita_open_files_tests PRIVATE fsw_engine)
  add_test(NAME vita_open_files_tests COMMAND vita_open_files_tests)
  add_executable(opaque_order_tests tests/opaque_order_tests.cpp)
  target_link_libraries(opaque_order_tests PRIVATE fsw_engine)
  add_test(NAME opaque_order_tests COMMAND opaque_order_tests)
  add_executable(scene_order_tests tests/scene_order_tests.cpp)
  target_link_libraries(scene_order_tests PRIVATE fsw_engine)
  if(NOT MSVC)
    target_compile_options(scene_order_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME scene_order_tests COMMAND scene_order_tests)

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

  # Sound: the native mixer (against the SPU2 reference model in tests/reference), the PS2 sound importer, the MMI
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
  # NAME (without .inc) from SHADER, with the given macros
  function(fsw_shader name shader)
    set(out ${fsw_platform_gen}/${name}.inc)
    add_custom_command(OUTPUT ${out}
      COMMAND ${FSW_GLSLC} -O -mfmt=num ${ARGN} -o ${out} ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/${shader}
      DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/${shader} ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/views.glsl
              ${CMAKE_CURRENT_SOURCE_DIR}/platform/shaders/fsr_easu.glsl VERBATIM)
    set(fsw_shader_incs ${fsw_shader_incs} ${out} PARENT_SCOPE)
  endfunction()
  foreach(shader overlay.vert overlay.frag gs.vert gs.frag mesh.vert remap.vert remap.frag fx.vert fx.frag fx_pc.frag fx_blur.frag
      whole.vert depth_resolve.frag depth_scale.frag easu.frag)
    fsw_shader(${shader} ${shader})
  endforeach()
  fsw_shader(fx_ms.frag fx.frag -DFSW_MS_DEPTH)  # with a multisampled depth (MSAA)
  fsw_shader(gs_ms.frag gs.frag -DFSW_MSAA)      # at more than one sample: alpha to coverage
  # both eyes of a headset in one pass
  foreach(shader gs.vert gs.frag mesh.vert remap.frag fx.frag fx_pc.frag fx_blur.frag)
    string(REPLACE "." "_mv." name ${shader})
    fsw_shader(${name} ${shader} -DFSW_MULTIVIEW)
  endforeach()
  fsw_shader(gs_ms_mv.frag gs.frag -DFSW_MSAA -DFSW_MULTIVIEW)
  # the short pixel programs of tile GPUs
  fsw_shader(mesh_tile.vert mesh.vert -DFSW_TILE)
  fsw_shader(mesh_tile_mv.vert mesh.vert -DFSW_TILE -DFSW_MULTIVIEW)
  fsw_shader(mesh_lightmap.vert mesh.vert -DFSW_TILE -DFSW_LIGHTMAP)
  fsw_shader(mesh_lightmap_mv.vert mesh.vert -DFSW_TILE -DFSW_LIGHTMAP -DFSW_MULTIVIEW)
  fsw_shader(mesh_rows.vert mesh.vert -DFSW_ROWS)
  fsw_shader(mesh_rows_mv.vert mesh.vert -DFSW_ROWS -DFSW_MULTIVIEW)
  fsw_shader(mesh_tile_rows.vert mesh.vert -DFSW_ROWS -DFSW_TILE)
  fsw_shader(mesh_tile_rows_mv.vert mesh.vert -DFSW_ROWS -DFSW_TILE -DFSW_MULTIVIEW)
  fsw_shader(mesh_lightmap_rows.vert mesh.vert -DFSW_ROWS -DFSW_TILE -DFSW_LIGHTMAP)
  fsw_shader(mesh_lightmap_rows_mv.vert mesh.vert -DFSW_ROWS -DFSW_TILE -DFSW_LIGHTMAP -DFSW_MULTIVIEW)
  fsw_shader(tile.frag tile.frag)
  fsw_shader(tile_ms.frag tile.frag -DFSW_MSAA)
  fsw_shader(tile_lightmap.frag tile.frag -DFSW_LIGHTMAP)
  fsw_shader(compose_mv.frag compose.frag -DFSW_MULTIVIEW)
  # what a headset's player holds in his hands
  fsw_shader(prop.vert prop.vert)
  fsw_shader(prop_mv.vert prop.vert -DFSW_MULTIVIEW)
  fsw_shader(prop.frag prop.frag)
  fsw_shader(quad.vert quad.vert)
  fsw_shader(quad_mv.vert quad.vert -DFSW_MULTIVIEW)
  fsw_shader(quad.frag quad.frag)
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

  add_library(fsw_imgui_core STATIC ${fsw_tp}/imgui/imgui.cpp ${fsw_tp}/imgui/imgui_draw.cpp
    ${fsw_tp}/imgui/imgui_tables.cpp ${fsw_tp}/imgui/imgui_widgets.cpp platform/stb_write_impl.cpp)
  target_include_directories(fsw_imgui_core SYSTEM PUBLIC ${fsw_tp}/imgui ${fsw_tp}/stb)
  target_compile_definitions(fsw_imgui_core PUBLIC IMGUI_DEFINE_MATH_OPERATORS)
  if(NOT MSVC)
    target_compile_options(fsw_imgui_core PRIVATE -w)
  endif()

  add_library(fsw_platform STATIC
    platform/openxr.cpp platform/log.cpp platform/fatal.cpp platform/stand_still.cpp platform/window.cpp platform/vk_display.cpp platform/pad.cpp platform/screen_keyboard.cpp platform/touch_input.cpp platform/audio.cpp platform/voice_io.cpp platform/permission.cpp
    platform/debug_overlay.cpp platform/vk_gs.cpp platform/vk_meshes.cpp platform/vk_gpu.cpp platform/vk_pipelines.cpp platform/prompt_atlas.cpp platform/open_url.cpp ${fsw_shader_incs} ${fsw_gcdb_header}
    ${fsw_menu_assets})
  if(ANDROID)
    target_sources(fsw_platform PRIVATE ${PROJECT_SOURCE_DIR}/android/multicast.cpp
                                ${PROJECT_SOURCE_DIR}/android/display_rate.cpp ${PROJECT_SOURCE_DIR}/android/power_state.cpp
                                ${PROJECT_SOURCE_DIR}/android/open_link.cpp)
  endif()
  target_include_directories(fsw_platform PRIVATE ${fsw_platform_gen} ${PROJECT_SOURCE_DIR}/third_party)
  target_link_libraries(fsw_platform PUBLIC fsw_engine fsw_imgui_core SDL2::SDL2 Vulkan::Vulkan)
  if(MINGW)
    target_link_libraries(fsw_platform PUBLIC SDL2::SDL2main winmm)
  endif()
  include(intro/film.cmake)
  if(FSW_BUILD_TESTS)
    add_executable(xr_tests tests/xr_tests.cpp)
    target_link_libraries(xr_tests PRIVATE fsw_platform)
    add_test(NAME xr_tests COMMAND xr_tests)
    add_executable(xr_pointing_tests tests/xr_pointing_tests.cpp)
    target_link_libraries(xr_pointing_tests PRIVATE fsw_platform)
    add_test(NAME xr_pointing_tests COMMAND xr_pointing_tests)
    add_executable(xr_rifle_tests tests/xr_rifle_tests.cpp)
    target_link_libraries(xr_rifle_tests PRIVATE fsw_platform)
    add_test(NAME xr_rifle_tests COMMAND xr_rifle_tests)
    add_executable(xr_signs_tests tests/xr_signs_tests.cpp)
    target_link_libraries(xr_signs_tests PRIVATE fsw_platform)
    add_test(NAME xr_signs_tests COMMAND xr_signs_tests)
    add_executable(xr_unmarked_tests tests/xr_unmarked_tests.cpp)
    target_link_libraries(xr_unmarked_tests PRIVATE fsw_platform)
    add_test(NAME xr_unmarked_tests COMMAND xr_unmarked_tests)
    add_executable(xr_held_tests tests/xr_held_tests.cpp)
    target_link_libraries(xr_held_tests PRIVATE fsw_platform)
    add_test(NAME xr_held_tests COMMAND xr_held_tests)
    add_executable(xr_tracking_tests tests/xr_tracking_tests.cpp)
    target_link_libraries(xr_tracking_tests PRIVATE fsw_platform)
    add_test(NAME xr_tracking_tests COMMAND xr_tracking_tests)
    add_executable(platform_input_tests tests/platform_input_tests.cpp)
    target_link_libraries(platform_input_tests PRIVATE fsw_platform)
    add_test(NAME platform_input_tests COMMAND platform_input_tests
        ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/steam_gamepad_info.ini)
  endif()
  if(NOT MSVC)
    target_compile_options(fsw_platform PRIVATE -Wall -Wextra)
    # (Vulkan structs are written `T x{VK_STRUCTURE_TYPE_...}`: the rest zero on purpose)
    set_source_files_properties(platform/openxr.cpp platform/vk_display.cpp platform/vk_gs.cpp platform/vk_meshes.cpp platform/vk_gpu.cpp platform/vk_pipelines.cpp PROPERTIES COMPILE_OPTIONS "-Wno-missing-field-initializers")
    # (stb_image's implementation)
    set_source_files_properties(platform/prompt_atlas.cpp PROPERTIES COMPILE_OPTIONS "-w")
  endif()
endif()
