# The files of a PS Vita program go on after it was in the background (engine/platform/vita_open_files.h)
function(fsw_vita_open_files program)
  target_sources(${program} PRIVATE ${PROJECT_SOURCE_DIR}/engine/platform/vita_open_files.cpp)
  foreach(call sceIoOpen sceIoClose sceIoRead sceIoPread sceIoWrite sceIoLseek sceIoLseek32 sceIoGetstatByFd
          sceIoDopen sceIoDread sceIoDclose)
    target_link_options(${program} PRIVATE "LINKER:--wrap=${call}")
  endforeach()
endfunction()
