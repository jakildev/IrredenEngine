set(RENDER_CORE_SRC
    src/active_canvas.cpp
    src/async_texture.cpp
    src/ir_render.cpp
    src/buffer.cpp
    src/framebuffer.cpp
    src/presented_main_color.cpp
    src/render_manager.cpp
    src/rendering_rm.cpp
    src/shader.cpp
    src/shader_sources.cpp
    src/startup.cpp
    src/texture.cpp
    src/vao.cpp
    src/voxel_pool_config.cpp
    src/image_data.cpp
    src/font_data.cpp
    src/glyph_atlas.cpp
    src/utf8.cpp
)

set(OPENGL_SRC
    src/ir_gl_api.cpp
    src/gl_wrap/GLAPITrace.cpp
    src/opengl/glad.c
    src/opengl/opengl_render_impl.cpp
    src/opengl/opengl_buffer.cpp
    src/opengl/opengl_texture.cpp
    src/opengl/opengl_shader.cpp
    src/opengl/opengl_framebuffer.cpp
    src/opengl/opengl_vertex_layout.cpp
)

set(METAL_SRC
    src/metal/metal_cpp_impl.cpp
    src/metal/metal_render_impl.cpp
    src/metal/metal_runtime.cpp
    src/metal/metal_buffer.cpp
    src/metal/metal_texture.cpp
    src/metal/metal_library.cpp
    src/metal/metal_pipeline.cpp
    src/metal/metal_framebuffer.cpp
    src/metal/metal_cocoa_bridge.mm
)

if(IR_isDarwin)
    # Find Metal and Foundation frameworks
    find_library(METAL_LIB Metal REQUIRED)
    find_library(FOUNDATION_LIB Foundation REQUIRED)
    find_library(QUARTZ_LIB QuartzCore REQUIRED)
    find_library(APPKIT_LIB AppKit REQUIRED)

    set(PLATFORM_LIBS ${METAL_LIB} ${FOUNDATION_LIB} ${QUARTZ_LIB} ${APPKIT_LIB})
endif()

if(IRREDEN_GRAPHICS_BACKEND STREQUAL "OPENGL")
    set(PLATFORM_SRC ${OPENGL_SRC})
elseif(IRREDEN_GRAPHICS_BACKEND STREQUAL "METAL")
    set(PLATFORM_SRC ${METAL_SRC})
endif()

# GLFW bundles the GL proc loader on Windows/MinGW, but on Linux we have to
# link libGL and libdl ourselves for glad to resolve symbols at runtime.
if(IR_isLinux)
    find_package(OpenGL REQUIRED)
    list(APPEND PLATFORM_LIBS OpenGL::GL ${CMAKE_DL_LIBS})
endif()

add_library(IrredenEngineRendering STATIC
    ${RENDER_CORE_SRC}
    ${PLATFORM_SRC}
)

# StbImage
include(${PROJECT_SOURCE_DIR}/cmake/ir_fetch_stb.cmake)
target_include_directories(
    IrredenEngineRendering PUBLIC
    ${stbimage_SOURCE_DIR}
)

# Build-time GLSL -> Metal source generation for the programs named in
# src/shaders/generated_metal.json. Declared before any irreden_bundle_assets
# call in this file. Off Metal it is fetched and built only under
# IRREDEN_SHADER_TRANSLATION_TOOLS, to check the translation, and nothing stages
# the output.
if(IRREDEN_GRAPHICS_BACKEND STREQUAL "METAL" OR IRREDEN_SHADER_TRANSLATION_TOOLS)
    include(${PROJECT_SOURCE_DIR}/cmake/ir_fetch_shader_translators.cmake)
    irreden_fetch_shader_translators()
    add_executable(
        ir_glsl_to_msl
        tools/glsl_to_msl.cpp
        ${PROJECT_SOURCE_DIR}/engine/ir_args.cpp
    )
    target_include_directories(ir_glsl_to_msl PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
    target_link_libraries(
        ir_glsl_to_msl PRIVATE
        glslang::glslang
        glslang::SPIRV
        glslang::glslang-default-resource-limits
        spirv-cross-msl
    )
    irreden_add_generated_metal()
endif()

if(IR_isDarwin)
    add_executable(
        IRMetalShaderCompile
        tools/metal_shader_compile.cpp
        ${PROJECT_SOURCE_DIR}/engine/ir_args.cpp
    )
    target_include_directories(
        IRMetalShaderCompile PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/metal
        ${PROJECT_SOURCE_DIR}/engine/include
    )
    target_link_libraries(IRMetalShaderCompile PRIVATE IrredenEngineRendering)
    irreden_bundle_assets(IRMetalShaderCompile)
endif()

target_link_libraries(
    IrredenEngineRendering PUBLIC
    IrredenEngineProfile
    IrredenEngineUtility
    IrredenEngineMath
    IrredenEngineInput
    IrredenEngineEntity
    IrredenEngineSystem
    IrredenEngineAsset
    IrredenEngineWindow
    # stbimage
    ${PLATFORM_LIBS}
)
target_include_directories(
    IrredenEngineRendering PUBLIC
    third_party/metal-cpp
)

target_include_directories(
    IrredenEngineRendering
    PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/engine/assets

)
