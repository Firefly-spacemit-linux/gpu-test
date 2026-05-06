cmake_minimum_required(VERSION 3.10)
project(vulkanDemo C)

set(CMAKE_C_STANDARD 11)

# set(CMAKE_BUILD_TYPE Debug)

find_package(Vulkan REQUIRED)
find_package(PkgConfig REQUIRED)

# Find required packages
pkg_check_modules(WAYLAND REQUIRED wayland-client)
pkg_check_modules(EGL REQUIRED egl)

# Include directories
include_directories(${CMAKE_CURRENT_SOURCE_DIR})
include_directories(${WAYLAND_INCLUDE_DIRS})
include_directories(${EGL_INCLUDE_DIRS})

# Add executable with protocol files copied from OpenGL demo
add_executable(gpu-vulkanTriangle 
    gpu-vulkanTriangle.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/source/xdg-shell-protocol.c
    ${CMAKE_CURRENT_SOURCE_DIR}/common/source/utils_egl.c
)

# Link libraries
target_link_libraries(gpu-vulkanTriangle 
    Vulkan::Vulkan
    ${WAYLAND_LIBRARIES}
    ${EGL_LIBRARIES}
    ${XKBCOMMON_LIBRARIES}
    m
    wayland-cursor
    wayland-egl
)

# Include protocol headers
target_include_directories(gpu-vulkanTriangle PRIVATE 
    ${CMAKE_CURRENT_BINARY_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/common/include
)

# Put runtime binary and generated SPV files in the build directory
set_target_properties(gpu-vulkanTriangle PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
)

# Optional: compile shaders at configure time if glslangValidator is available
find_program(GLSLANG_VALIDATOR glslangValidator)
if(GLSLANG_VALIDATOR)
    message(STATUS "Found glslangValidator: ${GLSLANG_VALIDATOR}")
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/vert.spv
        COMMAND ${GLSLANG_VALIDATOR} -V ${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.vert -o ${CMAKE_CURRENT_BINARY_DIR}/vert.spv
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.vert
        COMMENT "Compiling vertex shader to SPIR-V"
    )
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/frag.spv
        COMMAND ${GLSLANG_VALIDATOR} -V ${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.frag -o ${CMAKE_CURRENT_BINARY_DIR}/frag.spv
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/triangle.frag
        COMMENT "Compiling fragment shader to SPIR-V"
    )
    add_custom_target(shaders ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/vert.spv ${CMAKE_CURRENT_BINARY_DIR}/frag.spv)
    add_dependencies(gpu-vulkanTriangle shaders)
endif()

install(
	TARGETS 
	gpu-vulkanTriangle
	DESTINATION "${CMAKE_INSTALL_PREFIX}/bin")

install(
	FILES
	${CMAKE_CURRENT_BINARY_DIR}/vert.spv
	${CMAKE_CURRENT_BINARY_DIR}/frag.spv
	DESTINATION "${CMAKE_INSTALL_PREFIX}/data")
