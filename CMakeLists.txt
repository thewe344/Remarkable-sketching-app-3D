cmake_minimum_required(VERSION 3.16)
project(orbiline VERSION 0.7 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ORBILINE_DESKTOP "Build the SDL2 desktop app" ON)
option(ORBILINE_RM2 "Build the reMarkable 2 app (Linux only)" OFF)
option(ORBILINE_TESTS "Build the unit tests" ON)

add_compile_options(-Wall -Wextra)

add_library(orbiline_core STATIC
  core/camera.cpp core/guide.cpp core/stroke.cpp core/document.cpp core/session.cpp core/session_select.cpp core/selection.cpp
  core/anchor.cpp core/correct.cpp core/eraser.cpp core/shape.cpp core/snap.cpp core/file.cpp core/gesture.cpp)
target_include_directories(orbiline_core PUBLIC ${CMAKE_SOURCE_DIR})

add_library(orbiline_render STATIC render/canvas.cpp render/text.cpp render/font_data.cpp render/icon.cpp render/brush.cpp
  render/export.cpp render/scene_renderer.cpp)
target_link_libraries(orbiline_render PUBLIC orbiline_core)

add_library(orbiline_app STATIC app/app.cpp app/library.cpp app/help.cpp app/view_cube.cpp)
target_link_libraries(orbiline_app PUBLIC orbiline_render)

if(ORBILINE_DESKTOP)
  find_package(SDL2 REQUIRED)
  add_executable(orbiline platform/desktop/main.cpp)
  if(TARGET SDL2::SDL2)
    target_link_libraries(orbiline PRIVATE orbiline_app SDL2::SDL2)
  else()
    target_include_directories(orbiline PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(orbiline PRIVATE orbiline_app ${SDL2_LIBRARIES})
  endif()
endif()

if(ORBILINE_RM2)
  add_executable(orbiline-rm2 platform/rm2/main.cpp platform/rm2/qtfb.cpp platform/rm2/pen.cpp
                 platform/rm2/touch.cpp)
  target_compile_definitions(orbiline-rm2 PRIVATE ORBILINE_VERSION="${PROJECT_VERSION}")
  target_link_libraries(orbiline-rm2 PRIVATE orbiline_app rt)
  target_link_options(orbiline-rm2 PRIVATE $<$<CONFIG:Release>:-s>)
endif()

if(ORBILINE_TESTS)
  enable_testing()
  add_executable(orbiline_tests tests/tests.cpp)
  target_link_libraries(orbiline_tests PRIVATE orbiline_app)
  add_test(NAME orbiline_tests COMMAND orbiline_tests)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(orbiline_pen_tests tests/pen_tests.cpp platform/rm2/pen.cpp platform/rm2/touch.cpp)
    target_link_libraries(orbiline_pen_tests PRIVATE orbiline_core)
    add_test(NAME orbiline_pen_tests COMMAND orbiline_pen_tests)
  endif()
endif()
