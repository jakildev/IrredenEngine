// The per-frame trixel canvas reset: it leaves the canvas empty and clears the
// distance texture exactly once, with and without an authored background.

#include <gtest/gtest.h>

#if defined(IR_GRAPHICS_OPENGL) || defined(IR_GRAPHICS_METAL)

#include "common/headless_gpu.hpp"

#include <irreden/entity/entity_manager.hpp>
#include <irreden/ir_constants.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/render/canvas_clear.hpp>
#include <irreden/render/components/component_triangle_canvas_background.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/rendering_rm.hpp>

#if defined(IR_GRAPHICS_OPENGL)
#include <irreden/render/ir_gl_api.hpp>
#endif

#include <cstdint>
#include <optional>
#include <vector>

namespace {

using IRComponents::BackgroundTypes;
using IRComponents::C_TriangleCanvasBackground;
using IRComponents::C_TriangleCanvasTextures;
using IRComponents::CanvasDistanceReset;

constexpr IRMath::ivec2 kCanvasSize{8, 6};
constexpr int kTexelCount = kCanvasSize.x * kCanvasSize.y;
constexpr int kEmpty = IRConstants::kTrixelDistanceMaxDistance;
constexpr int kOccupied = 17;

#if defined(IR_GRAPHICS_OPENGL)

PFNGLCLEARTEXIMAGEPROC g_forwardClearTexImage = nullptr;
int g_redIntegerClears = 0;

void APIENTRY countClear(GLuint id, GLint level, GLenum format, GLenum type, const void *data) {
    if (format == GL_RED_INTEGER) {
        ++g_redIntegerClears;
    }
    g_forwardClearTexImage(id, level, format, type, data);
}

// Counts integer-red texture clears issued through the GL dispatch table. The
// distance texture is the only canvas texture cleared with that format.
class ScopedDistanceClearCounter {
  public:
    ScopedDistanceClearCounter() {
        g_forwardClearTexImage = ENG_API->glClearTexImage;
        g_redIntegerClears = 0;
        ENG_API->glClearTexImage = countClear;
    }
    ~ScopedDistanceClearCounter() {
        ENG_API->glClearTexImage = g_forwardClearTexImage;
    }
    ScopedDistanceClearCounter(const ScopedDistanceClearCounter &) = delete;
    ScopedDistanceClearCounter &operator=(const ScopedDistanceClearCounter &) = delete;

    int count() const {
        return g_redIntegerClears;
    }
};

#endif

class CanvasResetTest : public IRTest::HeadlessGpuTest {
  protected:
    void SetUp() override {
        IRTest::HeadlessGpuTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        resources_.emplace(32);
        canvas_.emplace(kCanvasSize);
        occupyDistances();
    }

    void TearDown() override {
        if (canvas_.has_value()) {
            canvas_->onDestroy();
            canvas_.reset();
        }
        resources_.reset();
        IRTest::HeadlessGpuTest::TearDown();
    }

    void occupyDistances() {
        const std::vector<int> occupied(kTexelCount, kOccupied);
        canvas_->writeDistances(IRMath::ivec2(0), kCanvasSize, occupied.data());
    }

    void expectDistances(int expected) {
        IRRender::device()->finish();
        std::vector<int> actual;
        canvas_->readDistances(actual);
        EXPECT_EQ(actual, std::vector<int>(kTexelCount, expected));
    }

    // Resets the occupied canvas as `entity` and checks the frame's contract.
    void expectOneClearToEmpty(IREntity::EntityId entity) {
        occupyDistances();
        ASSERT_TRUE(canvas_->holdsQueriedContent());
#if defined(IR_GRAPHICS_OPENGL)
        {
            const ScopedDistanceClearCounter clears;
            IRSystem::clearCanvasAndDistances(entity, *canvas_);
            EXPECT_EQ(clears.count(), 1);
        }
#else
        IRSystem::clearCanvasAndDistances(entity, *canvas_);
#endif
        expectDistances(kEmpty);
        EXPECT_FALSE(canvas_->holdsQueriedContent());
    }

    IREntity::EntityManager entityManager_;
    std::optional<IRRender::RenderingResourceManager> resources_;
    std::optional<C_TriangleCanvasTextures> canvas_;
};

TEST_F(CanvasResetTest, PlainResetClearsDistancesOnceToEmpty) {
    expectOneClearToEmpty(IREntity::createEntity());
}

TEST_F(CanvasResetTest, BackgroundResetClearsDistancesOnceToEmpty) {
    const std::vector<IRMath::Color> colors{
        IRMath::Color{10, 20, 30, 255},
        IRMath::Color{40, 50, 60, 255}
    };
    // One type per way a background resets: a flat colour, uploaded texels, and
    // no colour write at all.
    for (const BackgroundTypes type :
         {BackgroundTypes::kSingleColor,
          BackgroundTypes::kGradientRandom,
          BackgroundTypes::kGradient}) {
        SCOPED_TRACE(static_cast<int>(type));
        expectOneClearToEmpty(
            IREntity::createEntity(C_TriangleCanvasBackground{type, colors, kCanvasSize})
        );
    }
}

TEST_F(CanvasResetTest, ColourResetsWriteDistancesOnlyWhenIncluded) {
    const IRMath::Color color{10, 20, 30, 255};
    const std::vector<IRMath::Color> texels(kTexelCount, color);
    std::vector<IRMath::Color> actual;

    canvas_->clear(CanvasDistanceReset::SKIP);
    expectDistances(kOccupied);
    canvas_->clearWithColor(color, CanvasDistanceReset::SKIP);
    expectDistances(kOccupied);
    canvas_->clearWithColorData(kCanvasSize, texels, CanvasDistanceReset::SKIP);
    expectDistances(kOccupied);
    canvas_->readColors(actual);
    ASSERT_EQ(actual.size(), texels.size());
    for (const IRMath::Color &texel : actual) {
        EXPECT_EQ(texel.toPackedRGBA(), color.toPackedRGBA());
    }

    canvas_->clearDistancesToEmpty();
    canvas_->clear(CanvasDistanceReset::SKIP);
    EXPECT_FALSE(canvas_->holdsQueriedContent());
    canvas_->clear();
    expectDistances(kEmpty);
    EXPECT_TRUE(canvas_->holdsQueriedContent());

    canvas_->clearDistancesToEmpty();
    canvas_->clearWithColor(color);
    expectDistances(kEmpty - 1);
    EXPECT_TRUE(canvas_->holdsQueriedContent());

    canvas_->clearDistancesToEmpty();
    canvas_->clearWithColorData(kCanvasSize, texels);
    expectDistances(kEmpty - 1);
    EXPECT_TRUE(canvas_->holdsQueriedContent());
}

} // namespace

#endif // IR_GRAPHICS_OPENGL || IR_GRAPHICS_METAL
