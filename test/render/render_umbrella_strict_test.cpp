// ir_render.hpp under IR_RENDER_STRICT_UMBRELLA (every first-party target
// defines it): the umbrella must not reach any render-internal header, and
// ir_render_internal.hpp must provide all of them. Header presence is read
// from the include guards; the second block re-reads them after the internal
// include, so a renamed guard fails here instead of passing vacuously.

#ifndef IR_RENDER_STRICT_UMBRELLA
#error "IrredenEngineTest must build with IR_RENDER_STRICT_UMBRELLA defined"
#endif

#include <irreden/ir_render.hpp>

#if defined(SHADER_NAMES_H) || defined(SHAPES_2D_H) || defined(SHADER_H) || defined(VAO_H) ||      \
    defined(IMAGE_DATA_H) || defined(IR_RENDER_INTERNAL_H)
#error "ir_render.hpp exports a render-internal header under IR_RENDER_STRICT_UMBRELLA"
#endif

#include <irreden/render/ir_render_internal.hpp>

#if !defined(SHADER_NAMES_H) || !defined(SHAPES_2D_H) || !defined(SHADER_H) || !defined(VAO_H) ||  \
    !defined(IMAGE_DATA_H)
#error "ir_render_internal.hpp is missing a render-internal header, or one renamed its guard"
#endif

#include <gtest/gtest.h>

#include <type_traits>

namespace {

static_assert(std::is_class_v<IRRender::ShaderPipeline>);
static_assert(std::is_class_v<IRRender::VertexLayout>);
static_assert(std::is_class_v<IRRender::ImageData>);
static_assert(IRShapes2D::kQuadIndicesLength == 6);

TEST(RenderUmbrellaStrict, InternalHeaderProvidesShaderPaths) {
    EXPECT_NE(IRRender::kFileVertDepthTestedPrimitives, nullptr);
}

} // namespace
