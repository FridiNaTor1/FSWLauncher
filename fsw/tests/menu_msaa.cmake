# Compare the same two shell frames on the active Vulkan driver. Enable validation when the loader can
# find it: a driver may render a plausible picture even with a multisampled resolve destination.
if(NOT DEFINED ENV{FSW_TEST_INSTALL} OR "$ENV{FSW_TEST_INSTALL}" STREQUAL "")
  message("SKIPPED: FSW_TEST_INSTALL is not set")
  return()
endif()
file(REMOVE_RECURSE "${OUT}")
file(MAKE_DIRECTORY "${OUT}")
if(NOT DEFINED ENV{VK_LOADER_LAYERS_ENABLE})
  set(ENV{VK_LOADER_LAYERS_ENABLE} "VK_LAYER_KHRONOS_validation")
endif()
# Skip the logos, open Profiles, then create the default profile without saving.
file(WRITE "${OUT}/menu.route" "FSWROUTE
340 Cross
365 Cross
390 Cross
525 Start
735 Circle
810 Cross
915 Cross
990 Cross
")
foreach(aa 4 0)
  set(base "${OUT}/aa${aa}")
  file(WRITE "${base}.ini" "[game]\nlanguage = ENG\n[display]\ninternal_height = 0\nanti_aliasing = ${aa}\n")
  execute_process(COMMAND "${FSW}" --data "$ENV{FSW_TEST_INSTALL}" --settings "${base}.ini" --headless
                  --size 1920x1080 --saves "${base}-saves" --replay "${OUT}/menu.route" --frames 1200
                  --screenshot "${base}.png" --screenshot-frame 715,1200 --log "${base}.log" --quiet
                  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  file(WRITE "${base}.txt" "${output}")
  if(NOT result EQUAL 0 OR output MATCHES "Validation Error|SYNC-HAZARD")
    message(FATAL_ERROR "Menu run failed (exit ${result}), see ${base}.txt")
  endif()
  file(READ "${base}.log" log)
  if(log MATCHES "null display|MSAA up to 1x")
    message("SKIPPED: Vulkan MSAA unavailable")
    return()
  endif()
  if(NOT log MATCHES "LaunchMenu[(]LoadProfileMenu[)]" OR NOT log MATCHES "LaunchMenu[(]MainMenu[)]"
     OR log MATCHES "no [248]x MSAA passes")
    message(FATAL_ERROR "Missing menu or render pass, see ${base}.log")
  endif()
endforeach()
foreach(frame 715 1200)
  execute_process(COMMAND "${COMPARE}" "${OUT}/aa0_${frame}.png" "${OUT}/aa4_${frame}.png"
                  COMMAND_ERROR_IS_FATAL ANY)
endforeach()
