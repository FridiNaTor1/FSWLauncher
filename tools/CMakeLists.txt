# Developer tools (not shipped): archive and format dumpers, the PCSX2 reference rig scripts.
# Every folder is optional: a source tree without the development-only tools configures, builds and tests without them.
function(fsw_optional_tool dir)
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/CMakeLists.txt")
    add_subdirectory(${dir})
  endif()
endfunction()

if(FSW_BUILD_TOOLS)
  foreach(dir bolt-dump lng-dump level-dump movie-dump snd-dump audio-compare tex-dump gsmem-view)
    fsw_optional_tool(${dir})
  endforeach()
  if(FSW_BUILD_TESTS)
    fsw_optional_tool(fx-ref)  # needs the test-only GS reference (engine/tests/reference)
  endif()
  if(FSW_BUILD_GAME)
    fsw_optional_tool(ui-view)  # needs the Vulkan platform layer
    fsw_optional_tool(model-view)
  endif()
endif()

# PCSX2 rig scripts (tools/pcsx2), Ghidra helpers (tools/ghidra) and the PC data survey (tools/pc-ref): pure-Python
# unit tests, no PCSX2 needed. Parts that need the Ghidra export or the installed game (FSW_TEST_INSTALL) skip
# themselves.
if(FSW_BUILD_TESTS)
  # The SPU2 voice model the audio tests compare the native mixer against (test reference only, never in the game).
  add_subdirectory(spu2-ref)
  find_package(Python3 3.10 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    # name:script (relative to tools/), registered only when the script is in the tree
    foreach(pair "pcsx2_tools:pcsx2/test_pcsx2tools.py" "lesson_checker:test_check_lesson.py"
                 "campaign_trace:test_campaign_trace.py"
                 # Ghidra-side helper: relocated chapter DLL vs EE memory of a savestate (synthetic data)
                 "ghidra_dll_memcheck:ghidra/test_dll_memcheck.py"
                 # FSW <-> Ten Hammers cross-map (synthetic exports)
                 "ghidra_th_xmap:ghidra/test_th_xmap.py"
                 # FSW PC <-> PS2 <-> Ten Hammers matcher (synthetic programs) and the PC data survey (synthetic headers)
                 "ghidra_pc_xmap:ghidra/test_pc_xmap.py" "pc_formats:pc-ref/test_pc_formats.py")
      string(REPLACE ":" ";" pair "${pair}")
      list(GET pair 0 name)
      list(GET pair 1 script)
      if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${script}")
        add_test(NAME ${name} COMMAND Python3::Interpreter -B ${CMAKE_CURRENT_SOURCE_DIR}/${script})
      endif()
    endforeach()
    if(TARGET update_tests AND UNIX AND NOT CMAKE_CROSSCOMPILING)
      add_test(NAME macos_update COMMAND Python3::Interpreter -B
               ${CMAKE_CURRENT_SOURCE_DIR}/release/test_macos_update.py $<TARGET_FILE:update_tests>)
    endif()
    if(TARGET fx-ref AND NOT CMAKE_CROSSCOMPILING)
      add_test(NAME display_dither COMMAND Python3::Interpreter -B
               ${CMAKE_CURRENT_SOURCE_DIR}/fx-ref/test_dither.py $<TARGET_FILE:fx-ref>)
    endif()
    if(TARGET level-dump)
      add_test(NAME level_compare COMMAND Python3::Interpreter -B ${CMAKE_CURRENT_SOURCE_DIR}/level-dump/test_compare.py)
    endif()
    if(TARGET fsw AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/check_lesson.py"
       AND EXISTS "${PROJECT_SOURCE_DIR}/fsw/tests/lesson_route.cmake")
      add_test(NAME ps2_usa_lesson1_intro
        COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw> -DPYTHON=${Python3_EXECUTABLE} -DPS2_USA=ON
                -DTOOLS=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/ps2_usa_lesson1_intro
                -P ${PROJECT_SOURCE_DIR}/fsw/tests/lesson_route.cmake)
      set_tests_properties(ps2_usa_lesson1_intro PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 120)
      add_test(NAME fsw_lesson1_intro
        COMMAND ${CMAKE_COMMAND} -DFSW=$<TARGET_FILE:fsw> -DPYTHON=${Python3_EXECUTABLE}
                -DTOOLS=${CMAKE_CURRENT_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lesson1_intro
                -P ${PROJECT_SOURCE_DIR}/fsw/tests/lesson_route.cmake)
      set_tests_properties(fsw_lesson1_intro PROPERTIES SKIP_REGULAR_EXPRESSION "SKIPPED:" TIMEOUT 120)
    endif()
  endif()
endif()
