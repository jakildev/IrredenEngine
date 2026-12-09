add_library(IrredenEngineMath STATIC
    src/ir_math.cpp
)

target_compile_options(
    IrredenEngineMath
    PUBLIC
    -O3
)

# GLM
FetchContent_Declare(
    glm
    GIT_REPOSITORY https://github.com/g-truc/glm
    GIT_TAG 6f14f4792a0cde5d0cf2c910506724d61cb95834
)
FetchContent_MakeAvailable(glm)

target_link_libraries(
    IrredenEngineMath
    PUBLIC
    glm
)

target_include_directories(
    IrredenEngineMath PUBLIC
    ${glm_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(IRREDEN_BUILD_TESTS)
    add_subdirectory(tests)
endif()
