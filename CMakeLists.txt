cmake_minimum_required(VERSION 3.20)
project(RetroLab VERSION 0.9.2 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Video, memory timing and CPU execution are independent of the Studio.
add_library(retrolab_core
  src/core.cpp
  src/state_hash.cpp
  src/hardware.cpp
  src/audio.cpp
  src/audio_explorer.cpp
  src/psg.cpp
  src/io.cpp
  src/dma.cpp
  src/video.cpp
  src/video_objects.cpp
  src/video_demo.cpp
  src/instruction.cpp
  src/cpu.cpp
  src/modes.cpp
  src/bios.cpp
)
target_include_directories(retrolab_core PUBLIC include)
if(MSVC)
  target_compile_options(retrolab_core PRIVATE /W4)
else()
  target_compile_options(retrolab_core PRIVATE -Wall -Wextra -Wpedantic)
endif()
# RetroMod codecs and detached edit session do not depend on the emulator.
add_library(retrolab_mod src/mod_patch.cpp src/mod_session.cpp src/mod_graphics.cpp)
target_include_directories(retrolab_mod PUBLIC include)
if(MSVC)
  target_compile_options(retrolab_mod PRIVATE /W4)
else()
  target_compile_options(retrolab_mod PRIVATE -Wall -Wextra -Wpedantic)
endif()
# Observation, detached experiments and explicit reversible debugger edits.
add_library(retrolab_debug
  src/debug.cpp
  src/provenance.cpp
  src/mod_resource.cpp
  src/timeline.cpp
  src/text_lab.cpp
  src/text_isolation.cpp
  src/text_origin.cpp
  src/text_raster_origin.cpp
  src/ram_search.cpp
  src/discovery.cpp
  src/discovery_session.cpp
)
find_package(Threads REQUIRED)
target_link_libraries(retrolab_debug PUBLIC retrolab_core Threads::Threads)
add_executable(retrolab src/main.cpp src/mod_cli.cpp)
target_link_libraries(retrolab PRIVATE retrolab_core retrolab_mod)
include(CTest)
if(BUILD_TESTING)
  add_executable(mod_tests tests/mod_tests.cpp)
  target_link_libraries(mod_tests PRIVATE retrolab_mod)
  add_test(NAME retromod COMMAND mod_tests)
  add_test(NAME retromod_cli COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:retrolab>
    -DWORK=${CMAKE_CURRENT_BINARY_DIR}/mod-cli-fixture -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/mod_cli.cmake)
  add_executable(retrolab_tests tests/core_tests.cpp)
  target_link_libraries(retrolab_tests PRIVATE retrolab_core)
  add_executable(bios_tests tests/bios_tests.cpp)
  target_link_libraries(bios_tests PRIVATE retrolab_core)
  add_test(NAME bios COMMAND bios_tests)
  add_executable(timeline_game EXCLUDE_FROM_ALL tests/timeline_game.cpp)
  target_link_libraries(timeline_game PRIVATE retrolab_debug)
  add_executable(timeline_tests tests/timeline_tests.cpp)
  target_link_libraries(timeline_tests PRIVATE retrolab_debug)
  add_test(NAME timeline COMMAND timeline_tests)
  add_executable(provenance_tests tests/provenance_tests.cpp)
  target_link_libraries(provenance_tests PRIVATE retrolab_debug)
  add_test(NAME provenance COMMAND provenance_tests)
  add_executable(mod_resource_tests tests/mod_resource_tests.cpp)
  target_link_libraries(mod_resource_tests PRIVATE retrolab_debug)
  add_test(NAME mod_resource COMMAND mod_resource_tests)
  add_executable(debug_tests tests/debug_tests.cpp)
  target_link_libraries(debug_tests PRIVATE retrolab_debug)
  add_test(NAME coverage COMMAND debug_tests)
  add_executable(text_lab_tests tests/text_lab_tests.cpp)
  target_link_libraries(text_lab_tests PRIVATE retrolab_debug)
  add_test(NAME text_lab COMMAND text_lab_tests)
  add_executable(text_origin_tests tests/text_origin_tests.cpp)
  target_link_libraries(text_origin_tests PRIVATE retrolab_debug)
  add_test(NAME text_origin COMMAND text_origin_tests)
  add_executable(discovery_tests tests/discovery_tests.cpp)
  target_link_libraries(discovery_tests PRIVATE retrolab_debug)
  add_test(NAME discovery COMMAND discovery_tests)
  add_executable(save_game EXCLUDE_FROM_ALL tests/save_game.cpp)
  target_link_libraries(save_game PRIVATE retrolab_core)
  add_executable(discovery_game EXCLUDE_FROM_ALL tests/discovery_game.cpp)
  target_link_libraries(discovery_game PRIVATE retrolab_debug)
  add_executable(video_tests tests/video_tests.cpp)
  target_link_libraries(video_tests PRIVATE retrolab_core)
  add_test(NAME video COMMAND video_tests)
  add_executable(hardware_tests tests/hardware_tests.cpp)
  target_link_libraries(hardware_tests PRIVATE retrolab_core)
  add_test(NAME hardware COMMAND hardware_tests)
  add_executable(psg_tests tests/psg_tests.cpp)
  target_link_libraries(psg_tests PRIVATE retrolab_core)
  add_test(NAME psg COMMAND psg_tests)
  add_executable(audio_explorer_tests tests/audio_explorer_tests.cpp)
  target_link_libraries(audio_explorer_tests PRIVATE retrolab_core)
  add_test(NAME audio_explorer COMMAND audio_explorer_tests)
  add_executable(audio_tests tests/audio_tests.cpp)
  target_link_libraries(audio_tests PRIVATE retrolab_core)
  add_test(NAME audio COMMAND audio_tests)
  add_test(NAME core COMMAND retrolab_tests)
  add_test(NAME cli_demo COMMAND retrolab demo)
endif()

option(RETROLAB_STUDIO "Build SDL3 viewer and PNG exporter" ON)
if(RETROLAB_STUDIO)
  find_package(SDL3 3.4 CONFIG QUIET)
  if(SDL3_FOUND)
    add_executable(retrolab_studio
      src/studio.cpp
      src/studio_audio.cpp
      src/panel.cpp
      src/panel_audio.cpp
      src/panel_resource.cpp
      src/panel_mod.cpp
      src/panel_time.cpp
      src/panel_text.cpp
      src/panel_origin.cpp
      src/panel_ram.cpp
      src/panel_coverage.cpp
    )
    add_library(retrolab_ocr src/text_ocr.cpp)
    target_link_libraries(retrolab_ocr PUBLIC retrolab_core)
    if(APPLE)
      enable_language(OBJCXX)
      set(CMAKE_OBJCXX_STANDARD 23)
      set(CMAKE_OBJCXX_STANDARD_REQUIRED ON)
      target_sources(retrolab_ocr PRIVATE src/text_ocr_macos.mm)
      target_compile_options(retrolab_ocr PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
      target_link_libraries(retrolab_ocr PRIVATE "-framework Foundation" "-framework CoreGraphics" "-framework Vision" "-framework CoreML")
    else()
      target_sources(retrolab_ocr PRIVATE src/text_ocr_stub.cpp)
    endif()
    target_link_libraries(retrolab_studio PRIVATE retrolab_debug retrolab_mod retrolab_ocr SDL3::SDL3)
    if(BUILD_TESTING)
      add_executable(text_ocr_tests tests/text_ocr_tests.cpp)
      target_link_libraries(text_ocr_tests PRIVATE retrolab_ocr)
      add_test(NAME text_ocr COMMAND text_ocr_tests)
      set_tests_properties(text_ocr PROPERTIES TIMEOUT 90)
    endif()
    if(BUILD_TESTING)
      add_test(NAME png COMMAND retrolab_studio --png --demo sunset.png)
      add_test(NAME studio COMMAND retrolab_studio --smoke)
      add_test(NAME debugger_ui COMMAND retrolab_studio --debug-shot)
      add_test(NAME studio_audio COMMAND retrolab_studio --audio-smoke)
      set_tests_properties(studio_audio PROPERTIES ENVIRONMENT "SDL_AUDIODRIVER=dummy" TIMEOUT 10)
      set_tests_properties(studio debugger_ui PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_RENDER_DRIVER=software" TIMEOUT 10)
    endif()
  else()
    message(STATUS "SDL3 >= 3.4 unavailable, building headless core only")
  endif()
endif()
