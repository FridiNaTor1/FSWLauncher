# ctest fsw_boot_headless: `fsw --headless --sim-hz 50 --frames 120` on the installed game (FSW_TEST_INSTALL); the boot log must
# show the loading picture, load the shell level and run the shell (no language menu, fsw.ini picks English: the
# copyright screen is up at the end), and the run must end after exactly 120 VBlanks.
# cmake -DFSW=<fsw> -DOUT=<dir> -P boot_headless.cmake
if(NOT DEFINED ENV{FSW_TEST_INSTALL} OR "$ENV{FSW_TEST_INSTALL}" STREQUAL "")
  message("SKIPPED: FSW_TEST_INSTALL is not set")
  return()
endif()
file(REMOVE_RECURSE "${OUT}")
file(MAKE_DIRECTORY "${OUT}")
file(WRITE "${OUT}/fsw.ini" "[game]\nlanguage = ENG\n[display]\nwidth = 0\nheight = 0\nwindow_mode = borderless\nvsync = 1\n")
execute_process(COMMAND "${FSW}" --data "$ENV{FSW_TEST_INSTALL}" --settings "${OUT}/fsw.ini" --headless --sim-hz 50 --frames 120
                        --size 1920x1080 --log "${OUT}/fsw.log" --screenshot "${OUT}/boot.png" --quiet
                RESULT_VARIABLE result TIMEOUT 100)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "fsw exited with ${result}")
endif()
file(READ "${OUT}/fsw.log" log)
foreach(expect
    "modules.blt: splash shown"
    "boot: MMI::InitInput: 2 controllers"
    "boot: RunLevel: level shell.pak"
    "boot: LoadChapterDLL(chapdlls/shell.rel): cut (DNAS module), not loaded"
    "boot: Input::Init: "
    "boot: MMI::InitAudio: native mixer"
    "boot: CSoundEngine::LoadMMASoundBanks: 11 banks, 274 samples loaded"
    "boot: LoadLevel(D:\\Chapters\\shell.pak): "
    "boot: InitLevel: 11 sound banks added"
    "boot: CUIFunctionHelper::SelectLanguage(1)"
    "boot: DisplayCopyrightScreen at VBlank"
    "boot: the platform stopped in the level (VBlank 120)"
    "boot: language: setting 1, system "
    "fsw: exit after 120 frames (--frames)")
  string(FIND "${log}" "${expect}" at)
  if(at LESS 0)
    message(FATAL_ERROR "the boot log has no \"${expect}\" (${OUT}/fsw.log)")
  endif()
endforeach()
message("boot log ok: ${OUT}/fsw.log")
