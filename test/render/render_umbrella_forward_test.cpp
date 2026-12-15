// ir_render.hpp as an out-of-tree consumer sees it, without
// IR_RENDER_STRICT_UMBRELLA: the deprecated forward must still export every
// render-internal header. Undefining the macro before the first include puts
// this translation unit in that configuration.

#undef IR_RENDER_STRICT_UMBRELLA

#include <irreden/ir_render.hpp>

#if !defined(SHADER_NAMES_H) || !defined(SHAPES_2D_H) || !defined(SHADER_H) || !defined(VAO_H) ||  \
    !defined(IMAGE_DATA_H)
#error "ir_render.hpp no longer forwards the render-internal headers"
#endif

#include <gtest/gtest.h>

#include <type_traits>

namespace {

static_assert(std::is_class_v<IRRender::ShaderPipeline>);
static_assert(std::is_class_v<IRRender::VertexLayout>);
static_assert(std::is_class_v<IRRender::ImageData>);
static_assert(IRShapes2D::kQuadIndicesLength == 6);

TEST(RenderUmbrellaForward, UmbrellaStillExportsShaderPaths) {
    EXPECT_NE(IRRender::kFileVertDepthTestedPrimitives, nullptr);
}

} // namespace
