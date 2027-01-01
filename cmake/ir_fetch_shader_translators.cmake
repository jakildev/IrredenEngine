# The one declaration of glslang and SPIRV-Cross, the two libraries behind
# ir_glsl_to_msl (engine/render/tools/glsl_to_msl.cpp). Only the Metal backend
# generates shader source, so only a Metal configure includes this file; an
# OpenGL configure fetches neither.
#
# Generated Metal text is a function of both pins: moving either one changes
# what every migrated kernel compiles to, so a bump is a perf and render change.
#
# A function, so the option values below stay out of the caller's scope.
function(irreden_fetch_shader_translators)
    include(FetchContent)
    include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ir_dependency_pins.cmake")

    # Static, whatever a sibling dependency cached: a build-time tool must not
    # need a runtime library path.
    set(BUILD_SHARED_LIBS OFF)

    # No SPIRV-Tools: the SPIR-V handed to SPIRV-Cross is glslang's unoptimized
    # output, which is the text the kernel-speed readings were taken on.
    set(ENABLE_OPT OFF CACHE BOOL "glslang: no SPIR-V optimizer" FORCE)
    set(ENABLE_HLSL OFF CACHE BOOL "glslang: no HLSL front end" FORCE)
    set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "glslang: no command-line tools" FORCE)
    set(GLSLANG_TESTS OFF CACHE BOOL "glslang: no tests" FORCE)
    set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "glslang: no install rules" FORCE)
    set(BUILD_EXTERNAL OFF CACHE BOOL "glslang: no External/ subprojects" FORCE)
    if(IRREDEN_CCACHE)
        # ccache rejects every translation unit that uses glslang's PCH.
        set(ENABLE_PCH OFF)
    endif()
    FetchContent_Declare(
        glslang
        GIT_REPOSITORY ${IR_PIN_GLSLANG_REPOSITORY}
        GIT_TAG ${IR_PIN_GLSLANG_TAG}
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL
    )

    set(SPIRV_CROSS_CLI OFF CACHE BOOL "SPIRV-Cross: no command-line tool" FORCE)
    set(SPIRV_CROSS_ENABLE_TESTS OFF CACHE BOOL "SPIRV-Cross: no tests" FORCE)
    set(SPIRV_CROSS_ENABLE_HLSL OFF CACHE BOOL "SPIRV-Cross: no HLSL back end" FORCE)
    set(SPIRV_CROSS_ENABLE_CPP OFF CACHE BOOL "SPIRV-Cross: no C++ back end" FORCE)
    set(SPIRV_CROSS_ENABLE_REFLECT OFF CACHE BOOL "SPIRV-Cross: no reflection back end" FORCE)
    set(SPIRV_CROSS_ENABLE_C_API OFF CACHE BOOL "SPIRV-Cross: no C API" FORCE)
    set(SPIRV_CROSS_ENABLE_UTIL OFF CACHE BOOL "SPIRV-Cross: no util library" FORCE)
    set(SPIRV_CROSS_SKIP_INSTALL ON CACHE BOOL "SPIRV-Cross: no install rules" FORCE)
    FetchContent_Declare(
        spirv_cross
        GIT_REPOSITORY ${IR_PIN_SPIRV_CROSS_REPOSITORY}
        GIT_TAG ${IR_PIN_SPIRV_CROSS_TAG}
        GIT_SHALLOW TRUE
        EXCLUDE_FROM_ALL
    )

    FetchContent_MakeAvailable(glslang spirv_cross)
endfunction()
