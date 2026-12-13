cmake_minimum_required(VERSION 3.18)
project(SmutaRD LANGUAGES C CXX)
find_package(SDL2 2.0.10 REQUIRED CONFIG)
set(engine_sources
    src/capture.cpp
    src/preferences.cpp
    src/world.cpp
    src/objects.cpp
    src/gameplay.cpp
    src/notices.cpp
    src/frontend.cpp
    src/doors.cpp
    src/lighting.cpp
    src/checkpoint.cpp
    src/effects.cpp
    src/audio.cpp
    src/audio_codecs.c
    src/sound_bank.cpp
    src/input.cpp
    src/scene.cpp
    src/software.cpp
    src/opengl.cpp
)
add_executable(smutard src/main.cpp ${engine_sources})
if(MINGW)
  target_link_options(smutard PRIVATE -Wl,--no-insert-timestamp)
endif()
add_executable(check-campaign EXCLUDE_FROM_ALL tools/research/check-campaign.cpp ${engine_sources})
target_compile_definitions(check-campaign PRIVATE SMUTARD_PROFILE_GL)
option(SMUTARD_COUNT_WRITES "Count software depth tests and writes in check-campaign (distorts timing)" OFF)
if(SMUTARD_COUNT_WRITES)
  target_compile_definitions(check-campaign PRIVATE SMUTARD_COUNT_WRITES)
endif()
add_executable(check-wall-occlusion EXCLUDE_FROM_ALL tools/research/check-wall-occlusion.cpp
               src/software.cpp src/lighting.cpp src/capture.cpp)
target_include_directories(check-wall-occlusion PRIVATE src)
add_executable(check-menu EXCLUDE_FROM_ALL tools/research/check-menu.cpp ${engine_sources})
add_executable(check-encounters EXCLUDE_FROM_ALL tools/research/check-encounters.cpp ${engine_sources})
add_executable(check-door-routes EXCLUDE_FROM_ALL tools/research/check-door-routes.cpp ${engine_sources})
add_executable(check-sprite-motion EXCLUDE_FROM_ALL tools/research/check-sprite-motion.cpp ${engine_sources})
add_executable(check-side-routes EXCLUDE_FROM_ALL tools/research/check-side-routes.cpp ${engine_sources})
add_executable(check-restart EXCLUDE_FROM_ALL tools/research/check-restart.cpp ${engine_sources})
add_executable(check-fight-input EXCLUDE_FROM_ALL tools/research/check-fight-input.cpp ${engine_sources})
set(localization_sources ${engine_sources})
list(REMOVE_ITEM localization_sources src/frontend.cpp)
add_executable(check-localization EXCLUDE_FROM_ALL tools/research/check-localization.cpp ${localization_sources})
foreach(target IN ITEMS smutard check-campaign check-menu check-restart check-fight-input check-localization
                        check-encounters check-door-routes check-sprite-motion check-side-routes check-wall-occlusion)
  target_compile_features(${target} PRIVATE cxx_std_17)
  target_compile_definitions(${target} PRIVATE SDL_MAIN_HANDLED)
  target_link_libraries(${target} PRIVATE SDL2::SDL2)
  if(MSVC)
    target_compile_options(${target} PRIVATE /utf-8)
  endif()
  if(MINGW)
    target_link_options(${target} PRIVATE -static)
  endif()
  if(WIN32)
    target_link_libraries(${target} PRIVATE shell32)
    add_custom_command(TARGET ${target} POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "$<TARGET_FILE:SDL2::SDL2>" "$<TARGET_FILE_DIR:${target}>")
  endif()
endforeach()
