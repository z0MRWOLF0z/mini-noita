cmake_minimum_required(VERSION 3.14)
project(vampphysics_noita CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Vendored Box2D 2.4.1 (used by the pixel rigid bodies)
set(BOX2D_BUILD_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_TESTBED OFF CACHE BOOL "" FORCE)
set(BOX2D_BUILD_DOCS OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/box2d EXCLUDE_FROM_ALL)

find_package(Threads REQUIRED)

# Portable engine library: cellular simulation, pixel rigid bodies, character
# controller, renderer, loom / vampcoder API, gameplay systems.
add_library(vampphysics STATIC
  src/vampphysics/core.cpp
  src/vampphysics/grid.cpp
  src/vampphysics/material.cpp
  src/vampphysics/simulation.cpp
  src/vampphysics/pixelbody.cpp
  src/vampphysics/character.cpp
  src/vampphysics/renderer.cpp
  src/vampphysics/event.cpp
  src/vampphysics/loom.cpp
  src/vampphysics/vampcoder_api.cpp
  src/vampphysics/rigidbody.cpp
  src/vampphysics/game/abilities.cpp
  src/vampphysics/game/enemy.cpp
  src/vampphysics/game/item.cpp
  src/vampphysics/game/world_gen.cpp)

target_include_directories(vampphysics PUBLIC include)
target_link_libraries(vampphysics PUBLIC box2d Threads::Threads)
if(MSVC)
  target_compile_options(vampphysics PRIVATE /W3 /utf-8)
endif()

enable_testing()
foreach(t test_physics test_bodies test_character test_gameplay test_all)
  add_executable(${t} src/tests/${t}.cpp)
  target_link_libraries(${t} PRIVATE vampphysics)
  add_test(NAME ${t} COMMAND ${t})
endforeach()

# Headless scenario renderers (write PPM images)
add_executable(scenes src/tools/scenes.cpp)
target_link_libraries(scenes PRIVATE vampphysics)
add_executable(bodies_scene src/tools/bodies_scene.cpp)
target_link_libraries(bodies_scene PRIVATE vampphysics)

# Playable game layer: renderer (lighting/bloom), wizard + customizer, wands, world gen, enemies.
add_library(notia_play STATIC
  src/play/look.cpp src/play/font.cpp src/play/wands.cpp src/play/world.cpp
  src/play/game.cpp src/play/render.cpp)
target_link_libraries(notia_play PUBLIC vampphysics)
if(MSVC)
  target_compile_options(notia_play PRIVATE /W3 /utf-8)
endif()

add_executable(test_play src/tests/test_play.cpp)
target_link_libraries(test_play PRIVATE notia_play)
add_test(NAME test_play COMMAND test_play)

# Headless driver: scripted input -> PPM screenshots (works on every platform)
add_executable(notia_headless src/play/main_headless.cpp)
target_link_libraries(notia_headless PRIVATE notia_play)

# The game itself (Windows / GDI). UNTESTED - no Windows toolchain was available while writing it.
if(WIN32)
  add_executable(notia WIN32 src/play/main_win32.cpp)
  target_link_libraries(notia PRIVATE notia_play user32 gdi32 winmm)
  if(MSVC)
    target_compile_options(notia PRIVATE /W3 /utf-8)
    target_link_options(notia PRIVATE /ENTRY:wWinMainCRTStartup)
  endif()
endif()
