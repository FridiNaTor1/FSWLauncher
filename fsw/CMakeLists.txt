# The Full Spectrum Warrior game code ported from SLES-531.14 (C:/FSW/FSW/...).
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/content-unify.txt)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/data/content-unify.txt" CONTENT_EDITS)
configure_file(main/content.inc.in content.inc @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS data/sound-timing.txt)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/data/sound-timing.txt" CONTENT_EDITS)
configure_file(main/content.inc.in sound-timing.inc @ONLY)

add_library(fsw_game_core STATIC
  network/command_packet.cpp
  network/voice.cpp
  network/turns.cpp
  network/sync_hash.cpp
  network/trade.cpp
  ui/live_menu.cpp
  ui/friends_menu.cpp
  network/handshake.cpp
  network/session.cpp
  network/team_order.cpp
  network/adhoc.cpp
  main/fswfile.cpp
  main/boot.cpp
  main/dllreg.cpp
  main/location.cpp
  main/menu_text.cpp
  main/settings.cpp
  main/pakview.cpp
  import/pc/pak.cpp
  import/pc/files.cpp
  import/pc/audio.cpp
  sound/xact.cpp
  import/pc/texture.cpp
  import/pc/mesh.cpp
  import/pc/handheld.cpp
  import/pc/scene.cpp
  main/level.cpp
  main/sharp_fonts.cpp
  import/ps2/scene_pak.cpp
  import/ps2/particle_pak.cpp
  import/ps2/light_tree_pak.cpp
  effects/particles.cpp
  effects/particle_render.cpp
  effects/effects_level.cpp
  effects/effects_manager.cpp
  effects/laser_aim.cpp
  effects/ambient.cpp
  effects/birds.cpp
  effects/flies.cpp
  effects/marks.cpp
  effects/projector.cpp
  effects/fog_of_war.cpp
  effects/camera_gfx.cpp
  effects/particle_storm.cpp
  main/wld.cpp
  main/content.cpp
  main/mission_load.cpp
  main/controller_reconnect.cpp
  main/mission_handler.cpp
  game/zero_world.cpp
  game/scene_manager.cpp
  game/objects.cpp
  game/flags.cpp
  game/window_object.cpp
  game/vehicle.cpp
  game/special_assets.cpp
  game/soldier.cpp
  game/pc_options.cpp
  game/pc_art.cpp
  game/kbm_bindings.cpp
  game/kbm_input.cpp
  game/soldier_tables.cpp
  game/dev_orders.cpp
  game/weapon.cpp
  game/ai.cpp
  game/ai_actions.cpp
  game/ai_pathfinder.cpp
  game/ai_fire.cpp
  game/ai_idle.cpp
  game/ai_los.cpp
  game/ai_threat.cpp
  game/rules_manager.cpp
  game/target_cursor.cpp
  game/ai_cellmap.cpp
  game/ai_tuning.cpp
  game/movement_cursor.cpp
  game/ui_config.cpp
  game/camera.cpp
  game/physics.cpp
  game/vehicle_friction.cpp
  game/projectile.cpp
  game/ragdoll.cpp
  game/input_map.cpp
  game/hud_cmd.cpp
  game/mission.cpp
  game/cinematic.cpp
  game/objective_manager.cpp
  game/orator.cpp
  game/ai_voice.cpp
  game/report.cpp
  game/hud_compass.cpp
  game/hud_designators.cpp
  game/hud_dpad.cpp
  game/hud_mesh.cpp
  game/hud_gps.cpp
  game/inven.cpp
  game/hud_config.cpp
  game/hud_widgets.cpp
  script/expression.cpp
  script/script_manager.cpp
  script/script.cpp
  script/triggers.cpp
  script/chapter1.cpp
  script/checkpoint.cpp
  script/chapter2.cpp
  script/chapter3.cpp
  script/chapter4.cpp
  script/chapter5.cpp
  script/chapter6.cpp
  script/training.cpp
  managers/random_manager.cpp
  managers/replay_manager.cpp
  sound/mma.cpp
  sound/sound_engine.cpp
  sound/timing.cpp
  sound/ambient_sound.cpp
  import/map_zoom_data.cpp
  ui/map_zoom.cpp
  ui/profile.cpp
  ui/multiplayer.cpp
  ui/shell.cpp
  ui/shell_layout.cpp
  ui/controller_help.cpp
  ui/display_menu.cpp
  ui/ui_controls.cpp
  ui/ui_core.cpp
  ui/ui_kbm.cpp
  ui/touch_ui.cpp
  ui/ui_menu.cpp
  ui/ui_video.cpp
  ui/vita_touch.cpp
  sky/sky.cpp
  utility/direct_file.cpp
  utility/ptree.cpp
  utility/zero_file.cpp
  video/video_table.cpp
)
target_include_directories(fsw_game_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(fsw_game_core PUBLIC fsw_engine)
# Co-op voice chat: Opus (cmake/opus.cmake). Without it the game builds with the voice option unavailable.
option(FSW_WITH_OPUS "Co-op voice chat with the Opus codec" ON)
include(${PROJECT_SOURCE_DIR}/cmake/opus.cmake)
if(TARGET fsw_opus)
  target_link_libraries(fsw_game_core PRIVATE fsw_opus)
  target_compile_definitions(fsw_game_core PRIVATE FSW_WITH_OPUS=1)
endif()
# The public WarriorSpy server is compiled in (network/warriorspy.h defaultHost / defaultKey). Development builds
# may point the game at a local server instead (FSW_WARRIORSPY_HOST / FSW_WARRIORSPY_KEY, fsw.ini [warriorspy] host /
# key); release packages are configured without the tests (the vita / windows-cross presets, android/build.py) or with
# -DFSW_WARRIORSPY_DEV_SERVER=OFF, and then no setting can change the server.
option(FSW_WARRIORSPY_DEV_SERVER "Development: let FSW_WARRIORSPY_HOST / fsw.ini choose a local WarriorSpy server"
       ${FSW_BUILD_TESTS})
# WarriorSpy online (every platform; the Vita's sockets are newlib's on sceNet, network/vita_net.cpp).
target_sources(fsw_game_core PRIVATE network/warriorspy.cpp network/peer.cpp network/friends.cpp network/account.cpp network/news.cpp network/nat.cpp
                                     network/link.cpp network/upnp.cpp network/browser.cpp network/lan.cpp ui/cross_save.cpp
                                     ui/online_menu.cpp ui/news_ticker.cpp ui/discord_menu.cpp)
if(VITA)
  # Ad hoc co-op between two handhelds (sceNetAdhocMatching + PDP).
  target_sources(fsw_game_core PRIVATE network/vita_net.cpp network/vita_adhoc.cpp)
  target_link_libraries(fsw_game_core PRIVATE SceNet_stub SceNetCtl_stub)
  include(${PROJECT_SOURCE_DIR}/cmake/vita_openssl.cmake)
endif()
if(NOT TARGET OpenSSL::Crypto)
  find_package(OpenSSL REQUIRED COMPONENTS Crypto)
endif()
target_link_libraries(fsw_game_core PRIVATE OpenSSL::Crypto)
if(WIN32)
  target_link_libraries(fsw_game_core PUBLIC ws2_32)
endif()
if(NOT MSVC)
  target_compile_options(fsw_game_core PRIVATE -Wall -Wextra)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
# The installer writes a language package. Unpacked and older installs can use
# the same table directly until their first pack or repair.
set(text_dir ${PROJECT_SOURCE_DIR}/fsw/data/text)
set(text_tools ${PROJECT_SOURCE_DIR}/tools/text)
set(ru_tables ${text_dir}/languages/Russian/text.txt ${text_dir}/game-RUS.txt ${text_dir}/port-RUS.txt)
set(ru_header ${CMAKE_CURRENT_BINARY_DIR}/russian_lng.h)
add_custom_command(OUTPUT ${ru_header}
  COMMAND Python3::Interpreter -B ${text_tools}/pack_language.py Russian.lng ${ru_tables}
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_BINARY_DIR}/Russian.lng -DOUTPUT=${ru_header}
          -DSYMBOL=russian_lng -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ${ru_tables} ${text_tools}/pack_language.py ${text_tools}/menu_text.py
          ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
add_custom_target(fsw_russian_text DEPENDS ${ru_header})
add_dependencies(fsw_game_core fsw_russian_text)
if(VITA)
  set_property(SOURCE game/objects.cpp game/mission.cpp game/physics.cpp main/mission_handler.cpp
    script/script_manager.cpp
    APPEND PROPERTY COMPILE_OPTIONS "$<$<CONFIG:Release>:-O3>")
  target_sources(fsw_game_core PRIVATE main/collision_patch.cpp main/motion_patch.cpp main/vita_patches.cpp)
  set_source_files_properties(main/vita_patches.cpp PROPERTIES INCLUDE_DIRECTORIES "${PROJECT_SOURCE_DIR}/third_party/stb")
  add_library(fsw_game ALIAS fsw_game_core)
else()
  # Only the regeneration tool links the importer without the embedded reference.
  find_package(ZLIB REQUIRED)
  target_sources(fsw_game_core PRIVATE main/collision_patch.cpp main/motion_patch.cpp)
  target_link_libraries(fsw_game_core PRIVATE ZLIB::ZLIB)
  set(collision_tools "${PROJECT_SOURCE_DIR}/tools/collision-patch")
  add_executable(collision-patch EXCLUDE_FROM_ALL "${collision_tools}/main.cpp")
  target_link_libraries(collision-patch PRIVATE fsw_game_core)
  set(embed "${collision_tools}/embed.py")
  set(patches "${CMAKE_CURRENT_SOURCE_DIR}/data/motion/soldier.fsm")
  foreach(level IN ITEMS training1 Chapter1_1 Chapter1_2 Chapter2_1 Chapter2_2
                         Chapter3_1 Chapter3_2 Chapter4_1 Chapter4_2 Chapter5_1
                         Chapter6_1 Chapter6_2 Epilogue1 Epilogue2)
    list(APPEND patches "${CMAKE_CURRENT_SOURCE_DIR}/data/collision/${level}.fsc")
  endforeach()
  add_custom_command(OUTPUT collision_data.cpp
    COMMAND Python3::Interpreter -B "${embed}" collision_data.cpp ${patches}
    DEPENDS "${embed}" ${patches} VERBATIM)
  add_library(fsw_game INTERFACE)
  add_library(fsw_collision STATIC collision_data.cpp)
  target_include_directories(fsw_collision PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(fsw_collision PRIVATE fsw_engine)
  target_link_libraries(fsw_game INTERFACE fsw_game_core fsw_collision)
endif()

if(FSW_BUILD_TOOLS AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(vita-trace EXCLUDE_FROM_ALL runtime/vita_main.cpp)
  target_link_libraries(vita-trace PRIVATE fsw_game)
  target_compile_options(vita-trace PRIVATE -Wall -Wextra)
endif()

if(FSW_BUILD_TESTS)
  add_executable(team_order_tests tests/team_order_tests.cpp)
  target_link_libraries(team_order_tests PRIVATE fsw_game)
  add_test(NAME team_order COMMAND team_order_tests)

  add_executable(command_packet_tests tests/command_packet_tests.cpp)
  target_link_libraries(command_packet_tests PRIVATE fsw_game)
  add_test(NAME command_packet COMMAND command_packet_tests)
  add_executable(datagram_path_tests tests/datagram_path_tests.cpp)
  target_link_libraries(datagram_path_tests PRIVATE fsw_game)
  add_test(NAME datagram_path COMMAND datagram_path_tests)
  add_executable(session_rate_tests tests/session_rate_tests.cpp)
  target_link_libraries(session_rate_tests PRIVATE fsw_game)
  add_test(NAME session_rate COMMAND session_rate_tests)

  add_executable(adhoc_tests tests/adhoc_tests.cpp)
  target_link_libraries(adhoc_tests PRIVATE fsw_game)
  add_test(NAME adhoc COMMAND adhoc_tests)
  set_tests_properties(adhoc PROPERTIES TIMEOUT 60)

  if(NOT VITA)
    add_executable(lan_tests tests/lan_tests.cpp)
    target_link_libraries(lan_tests PRIVATE fsw_game)
    add_test(NAME lan COMMAND lan_tests)
    set_tests_properties(lan PROPERTIES TIMEOUT 60)
  endif()

  add_executable(warriorspy_tests tests/warriorspy_tests.cpp)
  target_link_libraries(warriorspy_tests PRIVATE fsw_game)
  add_test(NAME warriorspy COMMAND warriorspy_tests)
  add_executable(friends_tests tests/friends_tests.cpp)
  target_link_libraries(friends_tests PRIVATE fsw_game)
  add_test(NAME friends COMMAND friends_tests)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_executable(peer_tests tests/peer_tests.cpp)
    target_link_libraries(peer_tests PRIVATE fsw_game)
    add_test(NAME warriorspy_local COMMAND ${Python3_EXECUTABLE} -B
      ${PROJECT_SOURCE_DIR}/tools/warriorspy/integration.py $<TARGET_FILE:peer_tests>)
    set_tests_properties(warriorspy_local PROPERTIES TIMEOUT 30)
    # The same session with every gameplay datagram through the encrypted relay.
    add_test(NAME warriorspy_relay COMMAND ${Python3_EXECUTABLE} -B
      ${PROJECT_SOURCE_DIR}/tools/warriorspy/integration.py $<TARGET_FILE:peer_tests> --relay)
    set_tests_properties(warriorspy_relay PROPERTIES TIMEOUT 90)
    # Two real-time players (turns, voice, a replay trade) through the relay.
    # tools/warriorspy/nattest.py --netns runs the NAT matrix on a Linux host.
    add_executable(coop_link_tests tests/coop_link_tests.cpp)
    target_link_libraries(coop_link_tests PRIVATE fsw_game)
    add_test(NAME warriorspy_relay_session COMMAND ${Python3_EXECUTABLE} -B
      ${PROJECT_SOURCE_DIR}/tools/warriorspy/nattest.py --loopback $<TARGET_FILE:coop_link_tests>)
    set_tests_properties(warriorspy_relay_session PROPERTIES TIMEOUT 120)
    # Internet mode: abuse limits, malformed input, relay authentication and caps.
    add_test(NAME warriorspy_server COMMAND ${Python3_EXECUTABLE} -B ${PROJECT_SOURCE_DIR}/tools/warriorspy/servertest.py)
    set_tests_properties(warriorspy_server PROPERTIES TIMEOUT 120)
    # The friends list: requests, presence, game invites as join tokens, limits, the schema migration.
    add_test(NAME warriorspy_friends COMMAND ${Python3_EXECUTABLE} -B ${PROJECT_SOURCE_DIR}/tools/warriorspy/friendstest.py)
    set_tests_properties(warriorspy_friends PROPERTIES TIMEOUT 120)
    # Two game clients with their own HOMEs: request -> accept -> presence -> invite -> join with the token.
    add_executable(friends_client tests/friends_client.cpp)
    target_link_libraries(friends_client PRIVATE fsw_game)
    add_test(NAME warriorspy_friends_clients COMMAND ${Python3_EXECUTABLE} -B
      ${PROJECT_SOURCE_DIR}/tools/warriorspy/friendsclients.py $<TARGET_FILE:friends_client>)
    set_tests_properties(warriorspy_friends_clients PROPERTIES TIMEOUT 90)
    # Encrypted registration / sign-in, key pinning, migration of old accounts,
    # the account website and a renamed player in the game list.
    add_executable(account_tests tests/account_tests.cpp)
    target_link_libraries(account_tests PRIVATE fsw_game)
    add_test(NAME warriorspy_accounts COMMAND ${Python3_EXECUTABLE} -B
      ${PROJECT_SOURCE_DIR}/tools/warriorspy/accounttest.py $<TARGET_FILE:account_tests>)
    set_tests_properties(warriorspy_accounts PROPERTIES TIMEOUT 180)
    # Admin: admin.py, the website's admin panel, the ticker message reaching two game clients, schema 5.
    add_test(NAME warriorspy_admin COMMAND ${Python3_EXECUTABLE} -B
      ${PROJECT_SOURCE_DIR}/tools/warriorspy/admintest.py $<TARGET_FILE:account_tests>)
    set_tests_properties(warriorspy_admin PROPERTIES TIMEOUT 180)
    # The game version check at sign-in (update required / newer version), the announced restart in the news, a
    # server from before the check.
    add_test(NAME warriorspy_versions COMMAND ${Python3_EXECUTABLE} -B
      ${PROJECT_SOURCE_DIR}/tools/warriorspy/versiontest.py $<TARGET_FILE:account_tests>)
    set_tests_properties(warriorspy_versions PROPERTIES TIMEOUT 120)
    # Self-update from a fake release feed: signed archives, refusals, the restart countdown, rollback (needs user
    # namespaces; skipped without).
    add_test(NAME warriorspy_update COMMAND ${Python3_EXECUTABLE} -B ${PROJECT_SOURCE_DIR}/tools/warriorspy/updatetest.py)
    set_tests_properties(warriorspy_update PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)
    # Cross-save: the schema 4 migration, the server's checks and two devices (upload on one, download on the other).
    add_executable(cross_save_client tests/cross_save_client.cpp)
    target_link_libraries(cross_save_client PRIVATE fsw_game)
    add_test(NAME warriorspy_cross_save COMMAND ${Python3_EXECUTABLE} -B
      ${PROJECT_SOURCE_DIR}/tools/warriorspy/crosssave.py $<TARGET_FILE:cross_save_client>)
    set_tests_properties(warriorspy_cross_save PROPERTIES TIMEOUT 120)
    add_executable(online_menu_tests tests/online_menu_tests.cpp)
    target_link_libraries(online_menu_tests PRIVATE fsw_game)
    add_test(NAME online_menu_local COMMAND ${Python3_EXECUTABLE} -B
      ${PROJECT_SOURCE_DIR}/tools/warriorspy/integration.py $<TARGET_FILE:online_menu_tests> --restart)
    set_tests_properties(online_menu_local PROPERTIES TIMEOUT 30)
  endif()
  add_executable(fsw_tests tests/fsw_tests.cpp tests/text_tests.cpp tests/ui_tests.cpp)
  target_link_libraries(fsw_tests PRIVATE fsw_game fsw_ps2_reference)
  if(NOT MSVC)
    target_compile_options(fsw_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME fsw_tests COMMAND fsw_tests)
  # Needs the installed game: FSW_TEST_INSTALL = install folder, else skipped (exit 77).
  add_test(NAME fsw_data_tests COMMAND fsw_tests --data)
  set_tests_properties(fsw_data_tests PROPERTIES SKIP_RETURN_CODE 77)

  # The ported boot pieces (CRC, pad chain, input recording, language paths, levels, DLL registry); `--data` reads
  # the splash and the language files of FSW_TEST_INSTALL (skipped, exit 77, when it is not set).
  # The PC options and the keyboard / mouse bindings (defaults = the Steam KeyMap.txt layout, rebind / conflicts /
  # reset, fsw.ini round trips, the pad mapping, FUN_10304620's edge scroll); `--keymap` compares a real KeyMap.txt
  # (FSW_TEST_KEYMAP, else skipped).
  add_executable(pcoptions_tests tests/pcoptions_tests.cpp)
  target_link_libraries(pcoptions_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(pcoptions_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME pcoptions_tests COMMAND pcoptions_tests)
  add_test(NAME pcoptions_keymap COMMAND pcoptions_tests --keymap)
  set_tests_properties(pcoptions_keymap PROPERTIES SKIP_RETURN_CODE 77)

  add_executable(boot_tests tests/boot_tests.cpp)
  target_link_libraries(boot_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(boot_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME boot_tests COMMAND boot_tests)
  add_test(NAME boot_data_tests COMMAND boot_tests --data)
  set_tests_properties(boot_data_tests PROPERTIES SKIP_RETURN_CODE 77)

  # Sound: the .mma reader, cue search, random generators, category volumes; `--data` loads every bank and sample of
  # FSW_TEST_INSTALL and plays a menu sound and the shell music through the native driver (exit 77 when not set).
  add_executable(sound_tests tests/sound_tests.cpp)
  target_link_libraries(sound_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(sound_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME sound_tests COMMAND sound_tests)
  add_test(NAME sound_data_tests COMMAND sound_tests --data)
  set_tests_properties(sound_data_tests PROPERTIES SKIP_RETURN_CODE 77)

  # Level .pak tables (synthetic); `--data`: every texture of every .pak decodes, Shell.pak's fonts / surfaces /
  # memory files resolve (FSW_TEST_INSTALL, else skipped with 77).
  add_executable(pc_pak_tests tests/pc_pak_tests.cpp)
  target_link_libraries(pc_pak_tests PRIVATE fsw_game)
  add_test(NAME pc_pak_tests COMMAND pc_pak_tests)
  add_test(NAME pc_pak_data COMMAND pc_pak_tests --data)
  add_test(NAME pc_audio_data COMMAND pc_pak_tests --audio)
  add_test(NAME pc_map_audio COMMAND pc_pak_tests --map-audio)
  add_test(NAME xbox_map_audio COMMAND pc_pak_tests --map-audio --xbox)
  set_tests_properties(pc_audio_data pc_map_audio xbox_map_audio PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME xbox_pak_data COMMAND pc_pak_tests --xbox)
  set_tests_properties(xbox_pak_data PROPERTIES SKIP_RETURN_CODE 77)
  set_tests_properties(pc_pak_data PROPERTIES SKIP_RETURN_CODE 77)

  add_executable(pak_tests tests/pak_tests.cpp)
  target_link_libraries(pak_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(pak_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME pak_tests COMMAND pak_tests)
  add_test(NAME pak_data_tests COMMAND pak_tests --data)
  set_tests_properties(pak_data_tests PROPERTIES SKIP_RETURN_CODE 77)

  # The mission level's game side (fsw/game): world file, LoadMesh / clone, scene manager list; `--data` builds Train1
  # as the game does and checks it against the mout1_start savestate's object list (FSW_TEST_INSTALL, else 77).
  add_executable(sharp_fonts_tests tests/sharp_fonts_tests.cpp)
  target_link_libraries(sharp_fonts_tests PRIVATE fsw_game)
  add_test(NAME sharp_fonts_data COMMAND sharp_fonts_tests)
  set_tests_properties(sharp_fonts_data PROPERTIES SKIP_RETURN_CODE 77)
  # The solver registry outlives solvers that statics keep until exit (tests/exit_order_tests.cpp)
  add_executable(exit_order_tests tests/exit_order_tests.cpp)
  target_link_libraries(exit_order_tests PRIVATE fsw_game)
  add_test(NAME exit_order COMMAND exit_order_tests)
  find_program(FSW_VALGRIND valgrind)
  if(FSW_VALGRIND AND NOT CMAKE_CXX_FLAGS MATCHES "-fsanitize")  # (a sanitizer build reports it itself)
    add_test(NAME exit_order_memcheck COMMAND ${FSW_VALGRIND} -q --error-exitcode=1 $<TARGET_FILE:exit_order_tests>)
  endif()
  add_executable(game_tests tests/game_tests.cpp)
  target_link_libraries(game_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(game_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME game_tests COMMAND game_tests)
  add_test(NAME game_data_tests COMMAND game_tests --data)
  add_test(NAME replay_activation_data COMMAND game_tests --replay-intro)
  set_tests_properties(replay_activation_data PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME patrol_data COMMAND game_tests --patrols)
  set_tests_properties(patrol_data PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME court_path_data COMMAND game_tests --court-path)
  set_tests_properties(court_path_data PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME baggage_path_data COMMAND game_tests --baggage-path)
  set_tests_properties(baggage_path_data PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME vehicle_data_tests COMMAND game_tests --vehicles)
  set_tests_properties(vehicle_data_tests PROPERTIES SKIP_RETURN_CODE 77)
  set_tests_properties(game_data_tests PROPERTIES SKIP_RETURN_CODE 77)
  # The main camera against PCSX2: tests/data/mout1_camtrace.txt (tools/pcsx2/camtrace.py from mout1_start, 100
  # ticks) replayed tick by tick through the ported CMainCamera (needs FSW_TEST_INSTALL for the collision, else 77).
  add_test(NAME game_camtrace COMMAND game_tests --camtrace ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_camtrace.txt)
  set_tests_properties(game_camtrace PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME game_inputtrace COMMAND game_tests --camtrace ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_inputtrace.txt)
  set_tests_properties(game_inputtrace PROPERTIES SKIP_RETURN_CODE 77)
  # The flyby: tests/data/mout1_flybytrace.txt (camtrace.py --keys from mout1_start: Triangle once the lesson unlocks
  # it, ticks 1500..1599: SwitchViewTo(Williams) -> 37 ticks of the slide state, then the team state).
  add_test(NAME game_flybytrace COMMAND game_tests --camtrace ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_flybytrace.txt)
  set_tests_properties(game_flybytrace PROPERTIES SKIP_RETURN_CODE 77)

  # The particle system: the PSE importer, states / emitters / effects / manager / winds, the renderers' quads, the
  # dev trigger; `--data` Train1.pak's library and every effect run to its end (FSW_TEST_INSTALL, else 77).
  add_executable(effects_tests tests/effects_tests.cpp)
  target_link_libraries(effects_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(effects_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME effects_tests COMMAND effects_tests)
  add_test(NAME effects_data_tests COMMAND effects_tests --data)
  set_tests_properties(effects_data_tests PROPERTIES SKIP_RETURN_CODE 77)

  # The configuration parser (ptree) and the sky: level.sky's handlers, the dome / flat geometry, the fog row.
  add_executable(sky_tests tests/sky_tests.cpp)
  target_link_libraries(sky_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(sky_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME sky_tests COMMAND sky_tests)

  # The AI's navigation and orders: unit tests; `--cells` Train1's cellmap against the original's in EE RAM
  # (tools/pcsx2/cellcap.py from mout1_start; tests/data/mout1_cells.txt holds its digest) (FSW_TEST_INSTALL, else 77).
  add_executable(ai_tests tests/ai_tests.cpp)
  target_link_libraries(ai_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(ai_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME ai_tests COMMAND ai_tests)
  add_test(NAME ai_cells COMMAND ai_tests --cells ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_cells.txt)
  set_tests_properties(ai_cells PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME ai_tuning COMMAND ai_tests --tuning ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_tuning.txt)
  set_tests_properties(ai_tuning PROPERTIES SKIP_RETURN_CODE 77)
  # The movement cursor against PCSX2: tests/data/mout1_cursortrace.txt (tools/pcsx2/cursortrace.py from mout1_start)
  add_test(NAME ai_cursortrace COMMAND ai_tests --cursortrace ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_cursortrace.txt)
  set_tests_properties(ai_cursortrace PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME ai_orders COMMAND ai_tests --orders ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_orders.txt)
  set_tests_properties(ai_orders PROPERTIES SKIP_RETURN_CODE 77)

  # The script system: expressions, actions, locks, the CIN / CSV readers, the orator, the MPAT / SPWN records;
  # `--data` train1.CIN and Speech.mma (Lesson 1's first lines and their cues; FSW_TEST_INSTALL, else 77).
  add_executable(script_tests tests/script_tests.cpp)
  target_link_libraries(script_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(script_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME script_tests COMMAND script_tests)
  add_test(NAME script_data_tests COMMAND script_tests --data)
  set_tests_properties(script_data_tests PROPERTIES SKIP_RETURN_CODE 77)

  # The soldiers' animation runtime: unit tests; `--data` the tables of Train1's soldier set; `--replay` PCSX2's
  # soldiers (tests/data/mout1_soldiers.txt: tools/pcsx2/soldiertrace.py + soldierreplay.py from mout1_start)
  # stepped tick by tick through CSoldier::Tick and compared (FSW_TEST_INSTALL, else 77).
  add_executable(soldier_tests tests/soldier_tests.cpp)
  target_link_libraries(soldier_tests PRIVATE fsw_game)
  if(NOT MSVC)
    target_compile_options(soldier_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME soldier_tests COMMAND soldier_tests)
  add_test(NAME soldier_data_tests COMMAND soldier_tests --data)
  set_tests_properties(soldier_data_tests PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME soldier_replay COMMAND soldier_tests --replay ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_soldiers.txt)
  set_tests_properties(soldier_replay PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME soldier_replay_move COMMAND soldier_tests --replay ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_move.txt)
  set_tests_properties(soldier_replay_move PROPERTIES SKIP_RETURN_CODE 77)
  # the LOD objects / choice / alpha against tools/pcsx2/lodcap.py captures (mout1_start as loaded, then 3 views)
  set(_lod ${CMAKE_CURRENT_SOURCE_DIR}/tests/data)
  add_test(NAME soldier_lod COMMAND soldier_tests --lod ${_lod}/mout1_lod_start.txt ${_lod}/mout1_lod_a.txt
           ${_lod}/mout1_lod_b.txt ${_lod}/mout1_lod_c.txt)
  set_tests_properties(soldier_lod PROPERTIES SKIP_RETURN_CODE 77)
  add_test(NAME soldier_head COMMAND soldier_tests --head ${_lod}/mout1_head.txt)
  set_tests_properties(soldier_head PROPERTIES SKIP_RETURN_CODE 77)
  # L1_OF_00's scripted point fire (Lesson1::OFFire) against tools/pcsx2/pointfirecap.py from l1_enemy
  add_test(NAME soldier_pointfire COMMAND soldier_tests --pointfire
           ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/lessons/lesson1/pointfire/of00_reference.txt)
endif()

if(VITA)
  include(${PROJECT_SOURCE_DIR}/cmake/vita.cmake)
elseif(FSW_BUILD_GAME)
  # The runtime the launcher starts: `fsw --data <install> --settings <fsw.ini>` (launcher/README.md).
  if(ANDROID)
    add_library(fsw SHARED runtime/main.cpp runtime/options_page.cpp)
  else()
    # the asset extract / rebuild tool rides in the desktop runtime (fsw/modding/asset_tool.h)
    add_executable(fsw runtime/main.cpp runtime/options_page.cpp modding/asset_tool.cpp)
    target_compile_definitions(fsw PRIVATE FSW_ASSET_TOOL=1)
    set_source_files_properties(modding/asset_tool.cpp PROPERTIES INCLUDE_DIRECTORIES "${PROJECT_SOURCE_DIR}/third_party/stb")
    if(FSW_BUILD_TESTS)
      add_executable(asset_tool_tests tests/asset_tool_tests.cpp modding/asset_tool.cpp)
      target_link_libraries(asset_tool_tests PRIVATE fsw_game)
      if(NOT MSVC)
        target_compile_options(asset_tool_tests PRIVATE -Wall -Wextra)
      endif()
      add_test(NAME asset_tool_tests COMMAND asset_tool_tests)
      add_test(NAME asset_tool_data COMMAND asset_tool_tests --data)
      set_tests_properties(asset_tool_data PROPERTIES SKIP_RETURN_CODE 77)
    endif()
  endif()
  target_link_libraries(fsw PRIVATE fsw_game fsw_platform)
  if(NOT MSVC)
    target_compile_options(fsw PRIVATE -Wall -Wextra)
  endif()

  if(FSW_BUILD_TESTS)
    # The boot chain on the installed game (FSW_TEST_INSTALL), headless: the log must reach the seam.
    add_test(NAME fsw_boot_headless COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw> -DOUT=${CMAKE_CURRENT_BINARY_DIR}/boot_test
             -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/boot_headless.cmake)
    set_tests_properties(fsw_boot_headless PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 120)
  endif()
  # The recorded-input routes (tools/routes, a development-only folder: without it these tests are not registered).
  if(FSW_BUILD_TESTS AND EXISTS "${PROJECT_SOURCE_DIR}/tools/routes")
    add_executable(menu_msaa_compare tests/menu_msaa.cpp)
    target_include_directories(menu_msaa_compare SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/stb)
    add_test(NAME fsw_menu_msaa COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw> -DCOMPARE=$<TARGET_FILE:menu_msaa_compare>
             -DOUT=${CMAKE_CURRENT_BINARY_DIR}/menu_msaa -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/menu_msaa.cmake)
    set_tests_properties(fsw_menu_msaa PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 180)

    add_test(NAME fsw_60hz_route COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw> -DROUTES=${PROJECT_SOURCE_DIR}/tools/routes
             -DOUT=${CMAKE_CURRENT_BINARY_DIR}/fsw_60hz_route -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/route60.cmake)
    set_tests_properties(fsw_60hz_route PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 600)
    # The front end route (tools/routes/frontend.route) and the saves round trip.
    foreach(lesson RANGE 0 5)
        set(route xbox_lesson${lesson}_route)
        if(lesson EQUAL 0)
            set(route xbox_frontend_route)
        endif()
        add_test(NAME ${route} COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw> -DPC_LESSON=${lesson}
                 -DROUTES=${PROJECT_SOURCE_DIR}/tools/routes -DOUT=${CMAKE_CURRENT_BINARY_DIR}/${route}
                 -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/xbox_route.cmake)
        set_tests_properties(${route} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 900)
    endforeach()
    add_test(NAME pc_frontend_route COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw>
             -DROUTE=${PROJECT_SOURCE_DIR}/tools/routes/frontend.route
             -DOUT=${CMAKE_CURRENT_BINARY_DIR}/pc_frontend_route -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/pc_boot.cmake)
    set_tests_properties(pc_frontend_route PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 200)
    add_test(NAME pc_lesson1_route COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw> -DROUTES=${PROJECT_SOURCE_DIR}/tools/routes
             -DOUT=${CMAKE_CURRENT_BINARY_DIR}/pc_lesson1_route -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/pc_lesson1.cmake)
    set_tests_properties(pc_lesson1_route PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 900)
    foreach(lesson RANGE 2 5)
        add_test(NAME pc_lesson${lesson}_route COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw>
                 -DPC_LESSON=${lesson} -DROUTE=${PROJECT_SOURCE_DIR}/tools/routes/pc_mout${lesson}.route
                 -DOUT=${CMAKE_CURRENT_BINARY_DIR}/pc_lesson${lesson}_route -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/pc_route.cmake)
        set_tests_properties(pc_lesson${lesson}_route PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 900)
    endforeach()
    function(ps2_route name script)
      foreach(platform IN ITEMS fsw ps2_usa ps2_pal)
        set(test ${platform}_${name}_route)
        set(out ${test})
        if(platform STREQUAL "fsw")
          set(out ${name}_route)
        endif()
        add_test(NAME ${test} COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw>
                 -DPLATFORM=${platform} -DROUTES=${PROJECT_SOURCE_DIR}/tools/routes
                 -DOUT=${CMAKE_CURRENT_BINARY_DIR}/${out} ${ARGN}
                 -DSCRIPT=${script} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/ps2_route.cmake)
        set_tests_properties(${test} PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 900)
      endforeach()
    endfunction()
    ps2_route(frontend frontend)
    foreach(lesson RANGE 2 5)
      ps2_route(lesson${lesson} lesson${lesson} -DROUTE=${PROJECT_SOURCE_DIR}/tools/routes/lesson${lesson}_complete.route)
    endforeach()
    # opt-in (FSW_TEST_LESSONS=1, fsw/tests/ps2_route.cmake): ctest -L lessons
    foreach(lesson RANGE 2 5)
      set_tests_properties(fsw_lesson${lesson}_route ps2_usa_lesson${lesson}_route ps2_pal_lesson${lesson}_route
                           PROPERTIES LABELS lessons)
    endforeach()
    function(ps2_orders name action frames)
      set(ref ${CMAKE_CURRENT_SOURCE_DIR}/tests/data/mout1_${action})
      ps2_route(${name} orders -DAI_TESTS=$<TARGET_FILE:ai_tests> -DFRAMES=${frames}
                -DROUTE=${PROJECT_SOURCE_DIR}/tools/routes/mout1_${action}.route
                -DREF=${ref}_checkpoints.txt -DSTEPS=${ref}_steps.txt)
    endfunction()
    ps2_orders(orders move 6275)
    ps2_orders(reorient reorient 5715)
    ps2_orders(soldier soldier 5625)
    ps2_orders(fire fire 5815)
  endif()
endif()

set(warriorspy_logo ${CMAKE_CURRENT_BINARY_DIR}/warriorspy_logo.h)
add_custom_command(OUTPUT ${warriorspy_logo}
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/warriorspy-logo.png
          -DOUTPUT=${warriorspy_logo} -DSYMBOL=warriorspy_logo -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ui/assets/warriorspy-logo.png ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
target_sources(fsw_game_core PRIVATE ui/service_logo.cpp ${warriorspy_logo})
set_source_files_properties(ui/service_logo.cpp PROPERTIES
  INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR};${PROJECT_SOURCE_DIR}/third_party/stb")

# The port's own menu art (tools/ui-art/ui_art.py, ui_remake.py; ui/our_art.h)
foreach(asset option-button option-button-focus option-selector option-selector-focus option-track
              option-track-focus option-cursor option-cursor-focus option-box option-box-focus option-checked
              option-checked-focus edit-grid edit-cursor
              browser-voice browser-voice-off browser-lock trade-available friend-online friend-request-received
              friend-request-sent game-invite-received vita-touch-rear vita-touch-front vita-touch-icons
              controller controller-vita
              pad-xbox pad-nintendo pad-steamdeck pad-steamcontroller pad-ps4 pad-ps5 pad-steamcontroller2026
              # the remade menu textures (tools/ui-art/ui_remake.py, notes/UI_REMAKE.md)
              list-window list-window-focus list-row list-row-focus list-arrow-up list-arrow-down
              shell-button shell-button-focus shell-selector shell-selector-focus slider slider-focus
              slider-cursor slider-cursor-focus timeline-bar timeline-bar-focus timeline-cursor timeline-cursor-focus
              panel-frame video-border edit-box password password-focus busy-box
              hud-back-tl hud-back-ar hud-back-g hud-back-r hud-frame-tl hud-frame-ar hud-frame-g hud-frame-r
              # the main menu's game logo (tools/brand/render.py)
              main-menu-logo
              # the Android touch controls' icons (tools/ui-art/touch_icons.py)
              touch-icons
              # the Online menu's Discord card (tools/brand/discord_qr.py; one of the two per platform is used)
              discord-qr discord-qr-vita)
  string(REPLACE "-" "_" image "${asset}")
  set(source ${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/${asset}.png)
  set(header ${CMAKE_CURRENT_BINARY_DIR}/our_art_${image}.h)
  add_custom_command(OUTPUT ${header}
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DOUTPUT=${header} -DSYMBOL=our_art_${image}
            -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${source} ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
  target_sources(fsw_game_core PRIVATE ${header})
endforeach()
target_sources(fsw_game_core PRIVATE ui/our_art.cpp)
set_source_files_properties(ui/our_art.cpp PROPERTIES
  INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR};${PROJECT_SOURCE_DIR}/third_party/stb")

# The port's menu text tables (main/menu_text.h), one header per table.
foreach(kind game port ui)
  foreach(code ENG FRE GER SPA ITA JPN KOR RUS)
    set(source ${CMAKE_CURRENT_SOURCE_DIR}/data/text/${kind}-${code}.txt)
    set(header ${CMAKE_CURRENT_BINARY_DIR}/text_${kind}_${code}.h)
    add_custom_command(OUTPUT ${header}
      COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DOUTPUT=${header} -DSYMBOL=text_${kind}_${code}
              -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
      DEPENDS ${source} ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
    target_sources(fsw_game_core PRIVATE ${header})
  endforeach()
endforeach()

# The bundled outline fonts (main/sharp_fonts.h; tools/fonts/build_fonts.py), embedded on every platform.
foreach(pair "font_ocra:OCRA.ttf" "font_console:NotoSans-Console.ttf" "font_cjk_jp:NotoSansMonoCJKjp-FSW.otf"
             "font_cjk_kr:NotoSansMonoCJKkr-FSW.otf")
  string(REPLACE ":" ";" pair "${pair}")
  list(GET pair 0 symbol)
  list(GET pair 1 file)
  set(source ${CMAKE_CURRENT_SOURCE_DIR}/data/fonts/${file})
  set(header ${CMAKE_CURRENT_BINARY_DIR}/${symbol}.h)
  add_custom_command(OUTPUT ${header}
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DOUTPUT=${header} -DSYMBOL=${symbol}
            -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${source} ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
  target_sources(fsw_game_core PRIVATE ${header})
endforeach()

target_include_directories(fsw_game_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

if(FSW_BUILD_TESTS)
  add_executable(content_tests tests/content_tests.cpp)
  target_link_libraries(content_tests PRIVATE fsw_game)
  add_test(NAME content_tests COMMAND content_tests)
  find_package(Python3 COMPONENTS Interpreter REQUIRED)
  add_test(NAME content_equality COMMAND Python3::Interpreter -B
           "${CMAKE_CURRENT_SOURCE_DIR}/tests/content_compare.py" $<TARGET_FILE:content_tests>)
  set_tests_properties(content_equality PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
endif()

add_executable(motion-patch EXCLUDE_FROM_ALL "${PROJECT_SOURCE_DIR}/tools/motion-patch/main.cpp")
target_link_libraries(motion-patch PRIVATE fsw_game)

# The development server override (FSW_WARRIORSPY_DEV_SERVER above; the level probe's online cycles need it too).
if(TARGET fsw AND (FSW_WARRIORSPY_DEV_SERVER OR FSW_LEVEL_CYCLER))
  target_compile_definitions(fsw PRIVATE FSW_WARRIORSPY_DEV_SERVER=1)
  message(STATUS "WarriorSpy: development server override on (not for release packages)")
endif()
if(TARGET vita-trace)
  target_compile_definitions(vita-trace PRIVATE FSW_WARRIORSPY_DEV_SERVER=1)
endif()
option(FSW_LEVEL_CYCLER "Build the level lifetime probe" OFF)
if(FSW_LEVEL_CYCLER)
  if(NOT VITA AND (NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT FSW_WITH_FFMPEG))
    message(FATAL_ERROR "Level probe requires Vita or Linux with FFmpeg")
  endif()
  target_sources(fsw PRIVATE runtime/cycle.cpp)
  target_compile_definitions(fsw PRIVATE FSW_LEVEL_CYCLER)
  if(VITA)
    target_sources(fsw PRIVATE runtime/vita_benchmark.cpp)
    foreach(call sceKernelAllocMemBlock sceKernelFreeMemBlock sceDisplayWaitVblankStart sceGxmDraw sceGxmSetFragmentTexture
            sceIoOpen sceIoRead sceIoPread sceIoLseek)
      target_link_options(fsw PRIVATE "LINKER:--wrap=${call}")
    endforeach()
    return()
  endif()
  if(FSW_BUILD_TESTS)
    add_test(NAME mission_reload COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw>
             -DOUT=${CMAKE_CURRENT_BINARY_DIR}/mission_reload -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/mission_reload.cmake)
    set_tests_properties(mission_reload PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 240)
  endif()
  foreach(call vkBindBufferMemory vkBindImageMemory vkAllocateMemory vkFreeMemory vkCreateBuffer vkDestroyBuffer vkCreateImage vkDestroyImage
          vkCreateDescriptorPool vkDestroyDescriptorPool vkCreateGraphicsPipelines vkDestroyPipeline
          avcodec_alloc_context3 avcodec_free_context)
    target_link_options(fsw PRIVATE "LINKER:--wrap=${call}")
  endforeach()
endif()

# boot.log perf2: file read time and bytes on the console (the level probe above wraps the same calls itself)
if(VITA)
  target_sources(fsw PRIVATE runtime/vita_io_stats.cpp)
  foreach(call sceIoRead sceIoPread)
    target_link_options(fsw PRIVATE "LINKER:--wrap=${call}")
  endforeach()
endif()
