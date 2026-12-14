add_library(IrredenEngineMath STATIC
    src/ir_math.cpp
)

include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/ir_dependency_pins.cmake")

# GLM
FetchContent_Declare(
    glm
    GIT_REPOSITORY ${IR_PIN_GLM_REPOSITORY}
    GIT_TAG ${IR_PIN_GLM_TAG}
)
FetchContent_MakeAvailable(glm)

target_link_libraries(
    IrredenEngineMath
    PUBLIC
    glm
    IrredenEnginePlatform
)

target_include_directories(
    IrredenEngineMath PUBLIC
    ${glm_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(IRREDEN_BUILD_TESTS)
    add_subdirectory(tests)
endif()
