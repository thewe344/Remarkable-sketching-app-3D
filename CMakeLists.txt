cmake_minimum_required(VERSION 3.16)
project(orbiline CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ORBILINE_DESKTOP "Build the SDL2 desktop app" ON)
option(ORBILINE_TESTS "Build the unit tests" ON)

add_compile_options(-Wall -Wextra)

add_library(orbiline_core STATIC
  core/camera.cpp core/guide.cpp core/stroke.cpp core/document.cpp core/session.cpp)
target_include_directories(orbiline_core PUBLIC ${CMAKE_SOURCE_DIR})

add_library(orbiline_render STATIC render/canvas.cpp render/scene_renderer.cpp)
target_link_libraries(orbiline_render PUBLIC orbiline_core)

if(ORBILINE_DESKTOP)
  find_package(SDL2 REQUIRED)
  add_executable(orbiline platform/desktop/main.cpp)
  if(TARGET SDL2::SDL2)
    target_link_libraries(orbiline PRIVATE orbiline_render SDL2::SDL2)
  else()
    target_include_directories(orbiline PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(orbiline PRIVATE orbiline_render ${SDL2_LIBRARIES})
  endif()
endif()

if(ORBILINE_TESTS)
  enable_testing()
  add_executable(orbiline_tests tests/tests.cpp)
  target_link_libraries(orbiline_tests PRIVATE orbiline_render)
  add_test(NAME orbiline_tests COMMAND orbiline_tests)
endif()
