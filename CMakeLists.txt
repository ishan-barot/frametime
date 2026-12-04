cmake_minimum_required(VERSION 3.21)
project(frametime LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(glfw3 CONFIG REQUIRED)
find_package(glad  CONFIG REQUIRED)
find_package(glm   CONFIG REQUIRED)
find_package(Stb REQUIRED)

add_executable(frametime
  src/main.cpp
  src/shader.cpp
  src/camera.cpp
  src/shadowmap.cpp
  src/gpuprofiler.cpp
  src/frustum.cpp
  src/benchmark.cpp
  src/golden.cpp
)

target_include_directories(frametime PRIVATE src ${Stb_INCLUDE_DIR})

target_link_libraries(frametime PRIVATE
  glfw
  glad::glad
  glm::glm
)

# watch the shaders in the repo, not the copies next to the exe, so saving in
# the editor reloads them live
target_compile_definitions(frametime PRIVATE
  FRAMETIME_SHADER_DIR="${CMAKE_SOURCE_DIR}/shaders")

if(MSVC)
  target_compile_options(frametime PRIVATE /W4 /permissive-)
else()
  target_compile_options(frametime PRIVATE -Wall -Wextra)
endif()

add_custom_command(TARGET frametime POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    ${CMAKE_SOURCE_DIR}/shaders $<TARGET_FILE_DIR:frametime>/shaders)