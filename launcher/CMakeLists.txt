cmake_minimum_required(VERSION 3.24)
project(gof_launcher C RC)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# HarryPotterGobletOfFire.exe: asks the language and the display mode, then starts gof_f.exe from its own folder.
# The icon is the game's (gof_icon.ico, copied to build\gof.ico by build.bat).
add_executable(launcher WIN32 launcher.c launcher.rc launcher.manifest)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/build/gof.ico)
  target_compile_definitions(launcher PRIVATE GOF_ICON)
endif()
set_target_properties(launcher PROPERTIES OUTPUT_NAME HarryPotterGobletOfFire)
target_compile_definitions(launcher PRIVATE UNICODE _UNICODE)
target_compile_options(launcher PRIVATE /W3 /utf-8)
target_link_libraries(launcher PRIVATE shell32 user32)
