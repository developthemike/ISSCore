cmake_minimum_required(VERSION 3.20)
project(ISSCore VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(ISSCORE_BUILD_GUI "Build the window with the maps and charts (needs GLFW and OpenGL)" ON)
option(ISSCORE_BUILD_TESTS "Build the unit tests" ON)

if(MSVC)
  set(ISSCORE_WARNINGS /W3 /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /utf-8)
else()
  set(ISSCORE_WARNINGS -Wall -Wextra)
endif()

# The map is compiled in, so that the program is a single file and works without a network.
set(MAP_SOURCE ${CMAKE_CURRENT_BINARY_DIR}/map_bin.cpp)
add_custom_command(
  OUTPUT ${MAP_SOURCE}
  COMMAND ${CMAKE_COMMAND} -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/data/map.bin -DOUTPUT=${MAP_SOURCE}
          -DSYMBOL=map_bin -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake
  DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/map.bin ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake
  COMMENT "Embedding the map"
  VERBATIM)

# Everything that does not need a window.
add_library(isscore_lib STATIC
  src/element_source.cpp
  src/elements.cpp
  src/geodesy.cpp
  src/map_data.cpp
  src/map_raster.cpp
  src/options.cpp
  src/passes.cpp
  src/report.cpp
  src/sgp4.cpp
  src/time_utils.cpp
  ${MAP_SOURCE})
target_include_directories(isscore_lib PUBLIC src)
target_compile_options(isscore_lib PRIVATE ${ISSCORE_WARNINGS})

add_executable(isscore src/main.cpp)
target_compile_options(isscore PRIVATE ${ISSCORE_WARNINGS})
target_link_libraries(isscore PRIVATE isscore_lib)
install(TARGETS isscore RUNTIME DESTINATION bin)

if(ISSCORE_BUILD_GUI)
  include(FetchContent)
  set(OpenGL_GL_PREFERENCE GLVND)
  find_package(OpenGL REQUIRED)
  find_package(Threads REQUIRED)
  find_package(glfw3 3.3 REQUIRED)

  # Dear ImGui is distributed as sources to compile in; download a pinned release.
  FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.93.0.tar.gz
    URL_HASH SHA256=f7bf6bc76e5d79d40d751096663e6c5d18daf08129dd52e7f7b09e4251c8eeee
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(imgui)
  add_library(isscore_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp)
  target_include_directories(isscore_imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
  target_compile_definitions(isscore_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS)
  target_link_libraries(isscore_imgui PUBLIC glfw OpenGL::GL ${CMAKE_DL_LIBS})

  target_sources(isscore PRIVATE src/charts.cpp src/gui.cpp src/map_view.cpp src/png.cpp src/theme.cpp)
  target_compile_definitions(isscore PRIVATE ISSCORE_GUI=1)
  target_link_libraries(isscore PRIVATE isscore_imgui Threads::Threads)
endif()

if(ISSCORE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
