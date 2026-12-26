# The launcher window: GLFW 3.4 (downloaded, pinned by hash, as in SafeHouse), Dear ImGui + its GLFW / OpenGL 3
# backends and glad (third_party/), stb_image / stb_image_write (third_party/stb).
# Android (`launcher`, the library of MainActivity): GLFW's interface over SDL (android/glfw_sdl.cpp) and OpenGL ES 3.
if(ANDROID)
  add_library(glfw INTERFACE)
  target_include_directories(glfw SYSTEM INTERFACE ${PROJECT_SOURCE_DIR}/third_party/glfw/include)
  target_link_libraries(glfw INTERFACE GLESv3)
else()
  include(FetchContent)
  set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(glfw
    URL https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.4
    URL_HASH SHA256=c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01)
  FetchContent_MakeAvailable(glfw)
endif()

set(fsw_tp ${PROJECT_SOURCE_DIR}/third_party)
add_library(fsw_ui_deps STATIC
  ${fsw_tp}/imgui/imgui.cpp ${fsw_tp}/imgui/imgui_draw.cpp ${fsw_tp}/imgui/imgui_tables.cpp ${fsw_tp}/imgui/imgui_widgets.cpp
  ${fsw_tp}/imgui/imgui_impl_glfw.cpp ${fsw_tp}/imgui/imgui_impl_opengl3.cpp
  ${fsw_tp}/glad/src/glad.c)
target_include_directories(fsw_ui_deps SYSTEM PUBLIC ${fsw_tp}/imgui ${fsw_tp}/glad/include ${fsw_tp}/stb)
target_compile_definitions(fsw_ui_deps PUBLIC GLFW_INCLUDE_NONE IMGUI_DEFINE_MATH_OPERATORS)
target_link_libraries(fsw_ui_deps PUBLIC glfw ${CMAKE_DL_LIBS})
# third-party code: not our warnings to fix
if(NOT MSVC)
  target_compile_options(fsw_ui_deps PRIVATE -w)
endif()

# Embedded files (launcher/ui/assets.cpp)
set(fsw_gen ${CMAKE_BINARY_DIR}/generated/launcher)
file(MAKE_DIRECTORY ${fsw_gen})
set(fsw_assets
  "font_cyrillic|fsw/data/fonts/NotoSans-Console.ttf"
  "font_cjk_jp|launcher/assets/fonts/NotoSansMonoCJKjp-Launcher.otf"
  "font_cjk_kr|launcher/assets/fonts/NotoSansMonoCJKkr-Launcher.otf"
  "font_body|launcher/assets/fonts/AtkinsonHyperlegible-Regular.ttf"
  "font_body_bold|launcher/assets/fonts/AtkinsonHyperlegible-Bold.ttf"
  "font_stencil|launcher/assets/fonts/BlackOpsOne-Regular.ttf"
  "font_mono|launcher/assets/fonts/ShareTechMono-Regular.ttf"
  "logo_fsw|launcher/assets/games/fsw.png"
  "logo_tenhammers|launcher/assets/games/fswth.png"
  "logo_warriorspy|launcher/assets/warriorspy.png"
  "icon_16|dist/linux/icons/hicolor/16x16/apps/fsw-launcher.png"
  "icon_32|dist/linux/icons/hicolor/32x32/apps/fsw-launcher.png"
  "icon_48|dist/linux/icons/hicolor/48x48/apps/fsw-launcher.png"
  "icon_64|dist/linux/icons/hicolor/64x64/apps/fsw-launcher.png"
  "icon_128|dist/linux/icons/hicolor/128x128/apps/fsw-launcher.png"
  "icon_256|dist/linux/icons/hicolor/256x256/apps/fsw-launcher.png"
  "prompts_xbox|launcher/assets/prompts/prompts_xbox.png"
  "prompts_playstation|launcher/assets/prompts/prompts_playstation.png"
  "prompts_nintendo|launcher/assets/prompts/prompts_nintendo.png"
  "prompts_steamcontroller|launcher/assets/prompts/prompts_steamcontroller.png"
  "prompts_steamcontroller2026|launcher/assets/prompts/prompts_steamcontroller2026.png"
  "prompts_steamdeck|launcher/assets/prompts/prompts_steamdeck.png"
  "gamecontrollerdb|third_party/gamecontrollerdb/gamecontrollerdb.txt"
  "notices|THIRD_PARTY_NOTICES.md")
set(fsw_asset_headers "")
foreach(entry IN LISTS fsw_assets)
  string(REPLACE "|" ";" parts "${entry}")
  list(GET parts 0 name)
  list(GET parts 1 source)
  set(header ${fsw_gen}/embedded_${name}.h)
  add_custom_command(OUTPUT ${header}
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${PROJECT_SOURCE_DIR}/${source} -DOUTPUT=${header} -DSYMBOL=fsw_${name} -P ${PROJECT_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${PROJECT_SOURCE_DIR}/${source} ${PROJECT_SOURCE_DIR}/cmake/embed.cmake VERBATIM)
  list(APPEND fsw_asset_headers ${header})
endforeach()

find_package(Threads REQUIRED)
if(ANDROID)
  set(fsw_launcher_target launcher)
  add_library(launcher SHARED ${PROJECT_SOURCE_DIR}/android/glfw_sdl.cpp ${PROJECT_SOURCE_DIR}/android/launcher_platform.cpp
    ${PROJECT_SOURCE_DIR}/engine/platform/screen_keyboard.cpp)
  target_link_libraries(launcher PRIVATE SDL2::SDL2)
  # (only SDL_main is called from outside; unreferenced game code goes)
  target_link_options(launcher PRIVATE "LINKER:--exclude-libs,ALL")
else()
  set(fsw_launcher_target fsw-launcher)
  add_executable(fsw-launcher ${PROJECT_SOURCE_DIR}/launcher/main.cpp ${PROJECT_SOURCE_DIR}/launcher/ui/platform.cpp)
endif()
if(FSW_RELEASE_BUILD)
  target_sources(${fsw_launcher_target} PRIVATE ${PROJECT_SOURCE_DIR}/engine/dev_switch_off.cpp)
endif()
target_sources(${fsw_launcher_target} PRIVATE
  ${PROJECT_SOURCE_DIR}/launcher/core/process.cpp
  ${PROJECT_SOURCE_DIR}/launcher/ui/app.cpp
  ${PROJECT_SOURCE_DIR}/launcher/ui/assets.cpp
  ${PROJECT_SOURCE_DIR}/launcher/ui/input.cpp
  ${PROJECT_SOURCE_DIR}/launcher/ui/l10n.cpp
  ${PROJECT_SOURCE_DIR}/launcher/ui/theme.cpp
  ${PROJECT_SOURCE_DIR}/launcher/ui/stb_write.cpp
  ${fsw_asset_headers})
target_include_directories(${fsw_launcher_target} PRIVATE ${PROJECT_SOURCE_DIR}/launcher ${fsw_gen})
target_compile_definitions(${fsw_launcher_target} PRIVATE FSW_LAUNCHER_GUI=1)
target_link_libraries(${fsw_launcher_target} PRIVATE fsw_launcher_core fsw_ui_deps Threads::Threads)
if(NOT MSVC)
  target_compile_options(${fsw_launcher_target} PRIVATE -Wall -Wextra)
endif()
if(WIN32)
  target_link_libraries(fsw-launcher PRIVATE shell32 ole32)
endif()
