// The pipeline suites' option resolution, presentation preconditions and
// lit-canvas check. No render device or World is created here.

#include <gtest/gtest.h>

#include <irreden/ir_entity.hpp>
#include <irreden/render/lit_canvas_check.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/render/pipeline_suite_create.hpp>
#include <irreden/render/pipeline_suite_unlit_world.hpp>

#include <stdexcept>
#include <vector>

namespace {

using IRPrefab::Pipeline::kPresent;
using IRPrefab::Pipeline::kPresentation;
using IRPrefab::Pipeline::kUnlitWorld;
using IRPrefab::Pipeline::kVoxelUpdate;
using IRPrefab::Pipeline::kWorldRender;
using IRPrefab::Pipeline::resolve;
using IRPrefab::Pipeline::Stage;
using IRPrefab::Pipeline::StageOptions;
using IRSystem::SystemName;
using Names = std::vector<SystemName>;

// `resolve()` never calls a factory, so option-resolution tests can use a null one.
Stage named(SystemName name) {
    return {name, nullptr};
}

TEST(PipelineSuite, DefaultsAreTheSharedStages) {
    EXPECT_EQ(
        resolve(kPresentation, {}),
        (Names{IRSystem::PERF_HUD, IRSystem::HELP_OVERLAY, IRSystem::HOVER_HELP})
    );
    EXPECT_EQ(
        resolve(kPresent, {}),
        (Names{
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::FRAMEBUFFER_TO_SCREEN,
            IRSystem::GUI_CANVAS_TO_SCREEN,
        })
    );
    EXPECT_EQ(
        resolve(kVoxelUpdate, {}),
        (Names{
            IRSystem::LOD_UPDATE,
            IRSystem::PROPAGATE_TRANSFORM,
            IRSystem::UPDATE_VOXEL_SET_CHILDREN,
            IRSystem::REBUILD_GRID_VOXELS,
            IRSystem::REBUILD_GRID_VOXELS_IMPLICIT,
        })
    );
    EXPECT_EQ(
        resolve(kWorldRender, {}),
        (Names{
            IRSystem::BUILD_LIGHT_OCCLUSION_GRID,
            IRSystem::VOXEL_TO_TRIXEL_STAGE_1,
            IRSystem::COMPUTE_VOXEL_AO,
            IRSystem::BAKE_SUN_SHADOW_MAP,
            IRSystem::COMPUTE_SUN_SHADOW,
            IRSystem::COMPUTE_LIGHT_VOLUME,
            IRSystem::LIGHTING_TO_TRIXEL,
        })
    );
}

TEST(PipelineSuite, PresentationOptionsCoverEveryOwnershipCombination) {
    using IRPrefab::Presentation::EscapeKey;
    using IRPrefab::Presentation::Options;
    using IRPrefab::Presentation::WidgetOwner;

    for (const EscapeKey escape : {EscapeKey::SETTINGS, EscapeKey::CLOSE, EscapeKey::UNBOUND}) {
        for (const WidgetOwner widgets : {WidgetOwner::SUITE, WidgetOwner::CREATION}) {
            const Options options{escape, widgets};
            EXPECT_EQ(
                IRPrefab::Presentation::includesSettings(options),
                escape == EscapeKey::SETTINGS
            );
            EXPECT_EQ(
                IRPrefab::Presentation::includesWidgetSystems(options),
                escape == EscapeKey::SETTINGS && widgets == WidgetOwner::SUITE
            );
        }
    }
}

TEST(PipelineSuite, CreationOwnedPresentationRequiresInputWidgetSystems) {
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;

    EXPECT_THROW(
        IRPrefab::Presentation::inputSystems(
            {.escape_ = IRPrefab::Presentation::EscapeKey::SETTINGS,
             .widgets_ = IRPrefab::Presentation::WidgetOwner::CREATION}
        ),
        std::runtime_error
    );
}

TEST(PipelineSuite, CreationOwnedPresentationRequiresRenderWidgetSystems) {
    IREntity::EntityManager entityManager;
    IRSystem::SystemManager systemManager;
    const IRSystem::SystemId textMarker = IRSystem::createFrameSystem("TextMarker", [] {});
    systemManager.recordEngineSystemId(IRSystem::TEXT_TO_TRIXEL, textMarker);

    EXPECT_THROW(
        IRPrefab::Presentation::renderSystems(
            {.escape_ = IRPrefab::Presentation::EscapeKey::SETTINGS,
             .widgets_ = IRPrefab::Presentation::WidgetOwner::CREATION}
        ),
        std::runtime_error
    );
}

TEST(PipelineSuite, WithLandsAtItsTableRow) {
    EXPECT_EQ(
        resolve(kPresent, {.with_ = {named(IRSystem::DEBUG_OVERLAY)}}),
        (Names{
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::DEBUG_OVERLAY,
            IRSystem::FRAMEBUFFER_TO_SCREEN,
            IRSystem::GUI_CANVAS_TO_SCREEN,
        })
    );
    // The caller's order of `with_` is not the created order: the table's is.
    EXPECT_EQ(
        resolve(
            kPresent,
            {.with_ = {named(IRSystem::SCREEN_TEXT), named(IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER)}}
        ),
        (Names{
            IRSystem::TRIXEL_TO_FRAMEBUFFER,
            IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER,
            IRSystem::FRAMEBUFFER_TO_SCREEN,
            IRSystem::GUI_CANVAS_TO_SCREEN,
            IRSystem::SCREEN_TEXT,
        })
    );
}

TEST(PipelineSuite, OmitDropsADefaultRow) {
    EXPECT_EQ(
        resolve(kPresent, {.omit_ = {IRSystem::GUI_CANVAS_TO_SCREEN}}),
        (Names{IRSystem::TRIXEL_TO_FRAMEBUFFER, IRSystem::FRAMEBUFFER_TO_SCREEN})
    );
}

TEST(PipelineSuite, UnlitWorldSelectsGeometryInWorldOrder) {
    EXPECT_EQ(resolve(kUnlitWorld, {}), (Names{IRSystem::VOXEL_TO_TRIXEL_STAGE_1}));
    EXPECT_EQ(
        resolve(kUnlitWorld, {.with_ = {named(IRSystem::SHAPES_TO_TRIXEL)}}),
        (Names{IRSystem::VOXEL_TO_TRIXEL_STAGE_1, IRSystem::SHAPES_TO_TRIXEL})
    );
    EXPECT_EQ(
        resolve(
            kUnlitWorld,
            {
                .with_ = {named(IRSystem::SHAPES_TO_TRIXEL)},
                .omit_ = {IRSystem::VOXEL_TO_TRIXEL_STAGE_1},
            }
        ),
        (Names{IRSystem::SHAPES_TO_TRIXEL})
    );
}

TEST(PipelineSuite, UnlitWorldRejectsNamesOutsideItsTable) {
    EXPECT_THROW(resolve(kUnlitWorld, {.omit_ = {IRSystem::COMPUTE_VOXEL_AO}}), std::runtime_error);
}

TEST(PipelineSuite, OmittedProviderAsserts) {
    // LIGHTING_TO_TRIXEL's create() looks up COMPUTE_LIGHT_VOLUME's buffers.
    EXPECT_THROW(
        resolve(kWorldRender, {.omit_ = {IRSystem::COMPUTE_LIGHT_VOLUME}}),
        std::runtime_error
    );
    // Omitting the consumer with it leaves no edge pointing backwards.
    EXPECT_NO_THROW(resolve(
        kWorldRender,
        {.omit_ = {IRSystem::COMPUTE_LIGHT_VOLUME, IRSystem::LIGHTING_TO_TRIXEL}}
    ));
}

TEST(PipelineSuite, NameOutsideTheTableAsserts) {
    EXPECT_THROW(resolve(kPresent, {.with_ = {named(IRSystem::LOD_UPDATE)}}), std::runtime_error);
    EXPECT_THROW(resolve(kPresent, {.omit_ = {IRSystem::LOD_UPDATE}}), std::runtime_error);
}

TEST(LitCanvasCheck, WarnsOnceForAPassWithNoMatchedCanvas) {
    IRPrefab::LitCanvas::UnmatchedPassCheck check;
    check.beginPass();
    EXPECT_TRUE(check.endPassShouldWarn());
    check.beginPass();
    EXPECT_FALSE(check.endPassShouldWarn());
}

TEST(LitCanvasCheck, SilentForAPassInWhichACanvasMatched) {
    IRPrefab::LitCanvas::UnmatchedPassCheck check;
    for (int pass = 0; pass < 3; ++pass) {
        check.beginPass();
        check.noteCanvas();
        EXPECT_FALSE(check.endPassShouldWarn());
    }
    // A later unmatched pass still warns: a match does not latch.
    check.beginPass();
    EXPECT_TRUE(check.endPassShouldWarn());
}

} // namespace
