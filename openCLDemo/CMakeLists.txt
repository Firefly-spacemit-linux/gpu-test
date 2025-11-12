cmake_minimum_required(VERSION 3.10)
project(OpenCLDemo)

# Define the OpenCL version
add_definitions(-DCL_TARGET_OPENCL_VERSION=300)  # For OpenCL 3.0

# Add Link Library
set(LINK_LIBRARIES
	PVROCL
)

add_executable(gpu-addDemo ${CMAKE_CURRENT_SOURCE_DIR}/add_demo.c)

target_link_libraries(gpu-addDemo ${LINK_LIBRARIES})

install(
	TARGETS 
	gpu-addDemo
	DESTINATION "${CMAKE_INSTALL_PREFIX}/bin")
