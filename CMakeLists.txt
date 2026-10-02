cmake_minimum_required(VERSION 3.16)
project(VulkanTest)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Get Vulkan packages
find_package(Vulkan REQUIRED COMPONENTS volk shaderc_combined)

# Add SDL3
add_subdirectory(vendored/SDL EXCLUDE_FROM_ALL)

# Get all the .cpp files under src/
file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_executable(${PROJECT_NAME} ${SOURCES})

# Assets path
target_compile_definitions(${PROJECT_NAME} PUBLIC
	RESOURCES_PATH="${CMAKE_CURRENT_SOURCE_DIR}/resources/")

target_include_directories(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")

target_link_libraries(${PROJECT_NAME} PRIVATE
	Vulkan::Vulkan
	Vulkan::volk
	Vulkan::shaderc_combined
	SDL3::SDL3
)
