cmake_minimum_required(VERSION 3.10)
project(OpenGLDemo)

add_definitions(-DSTB_IMAGE_IMPLEMENTATION)
add_definitions(-DNDEBUG)

# Define a public source file list
set(COMMON_SOURCE_FILES
	${CMAKE_CURRENT_SOURCE_DIR}/common/source/xdg-shell-protocol.c
	${CMAKE_CURRENT_SOURCE_DIR}/common/source/utils_opengles.c
)

# set(CMAKE_BUILD_TYPE Debug)

include_directories(
	${CMAKE_CURRENT_SOURCE_DIR}/common/include/
)

# Add Link Library
set(LINK_LIBRARIES
    EGL
    GLESv2
    wayland-client
    wayland-server
    wayland-egl
    m
    wayland-cursor
	gbm
)

add_executable(gpu-cubeDemo ${CMAKE_CURRENT_SOURCE_DIR}/cube_demo.c ${COMMON_SOURCE_FILES})
add_executable(gpu-textureDemo ${CMAKE_CURRENT_SOURCE_DIR}/texture_square_rotation_demo.c ${COMMON_SOURCE_FILES})
add_executable(gpu-squareDemo ${CMAKE_CURRENT_SOURCE_DIR}/square_demo.c ${COMMON_SOURCE_FILES})
add_executable(gpu-triangleDemo ${CMAKE_CURRENT_SOURCE_DIR}/triangle_demo.c ${COMMON_SOURCE_FILES})
add_executable(gpu-cubeTextureDemo ${CMAKE_CURRENT_SOURCE_DIR}/cube_texture_demo.c ${COMMON_SOURCE_FILES})
add_executable(gpu-externalTextureDemo ${CMAKE_CURRENT_SOURCE_DIR}/cube_externalTexture_demo.c ${COMMON_SOURCE_FILES})
add_executable(gpu-yuv420PitchCheck ${CMAKE_CURRENT_SOURCE_DIR}/yuv420_pitch_check.c ${COMMON_SOURCE_FILES})

target_link_libraries(gpu-cubeDemo ${LINK_LIBRARIES})
target_link_libraries(gpu-textureDemo ${LINK_LIBRARIES})
target_link_libraries(gpu-squareDemo ${LINK_LIBRARIES})
target_link_libraries(gpu-triangleDemo ${LINK_LIBRARIES})
target_link_libraries(gpu-cubeTextureDemo ${LINK_LIBRARIES})
target_link_libraries(gpu-externalTextureDemo ${LINK_LIBRARIES})
target_link_libraries(gpu-yuv420PitchCheck ${LINK_LIBRARIES})

install(
	TARGETS
	gpu-cubeDemo 
	gpu-textureDemo 
	gpu-squareDemo 
	gpu-triangleDemo
	gpu-cubeTextureDemo
	gpu-externalTextureDemo
	gpu-yuv420PitchCheck
	DESTINATION "${CMAKE_INSTALL_PREFIX}/bin")

file(GLOB IMAGE_FILES "data/*.png")
install(
	FILES ${IMAGE_FILES}
    DESTINATION "${CMAKE_INSTALL_PREFIX}/data")