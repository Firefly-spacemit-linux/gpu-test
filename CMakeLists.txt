cmake_minimum_required(VERSION 3.10)

project(k1x-gpu-test VERSION 1.0.2 LANGUAGES C)

# set(CMAKE_INSTALL_RPATH /usr/lib)
# set(CMAKE_BUILD_RPATH /usr/lib)

add_subdirectory(openGLDemo)
add_subdirectory(vulkanDemo)
add_subdirectory(openCLDemo)
