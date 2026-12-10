# Scratch build for the route (c) generator. Not part of the engine build: configure it in
# its own directory, e.g.
#   cmake -S spike/single-source-shaders/route_c -B /tmp/glsl2msl-build -DCMAKE_BUILD_TYPE=Release
#   cmake --build /tmp/glsl2msl-build -j8 --target glsl2msl
cmake_minimum_required(VERSION 3.20)
project(glsl2msl CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

set(GLSLANG_PIN vulkan-sdk-1.4.363.0)
set(SPIRV_CROSS_PIN vulkan-sdk-1.4.363.0)

# No SPIRV-Tools: the SPIR-V handed to SPIRV-Cross is glslang's unoptimized output.
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(glslang
    GIT_REPOSITORY https://github.com/KhronosGroup/glslang.git
    GIT_TAG ${GLSLANG_PIN}
    GIT_SHALLOW TRUE)

set(SPIRV_CROSS_CLI OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_CPP OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_REFLECT OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_C_API OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_ENABLE_UTIL OFF CACHE BOOL "" FORCE)
set(SPIRV_CROSS_SKIP_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(spirv_cross
    GIT_REPOSITORY https://github.com/KhronosGroup/SPIRV-Cross.git
    GIT_TAG ${SPIRV_CROSS_PIN}
    GIT_SHALLOW TRUE)

FetchContent_MakeAvailable(glslang spirv_cross)

add_executable(glsl2msl glsl2msl.cpp)
target_link_libraries(glsl2msl PRIVATE
    glslang::glslang glslang::SPIRV glslang::glslang-default-resource-limits
    spirv-cross-msl)
