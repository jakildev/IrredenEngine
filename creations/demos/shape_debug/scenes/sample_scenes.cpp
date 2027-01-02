#include "scenes.hpp"

#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/canvas_draw.hpp>

#include "../glitch_fixture.hpp"
#include "../glitch_subject_fixture.hpp"
#include "../post_effects_fixture.hpp"
#include "../gui_test/lod_prefab_scenes.hpp"
#include "../shape_debug_capture.hpp"
#include "../shape_debug_verification.hpp"

#include <array>
#include <string>
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/render/components/component_canvas_light_volume.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>

#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/common/rotation_mode.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/text_metrics.hpp>
#include <irreden/render/widgets.hpp>
#include <irreden/render/components/component_gui_position.hpp>
#include <irreden/render/components/component_text_segment.hpp>
#include <irreden/render/components/component_text_style.hpp>
#include <irreden/render/viewport.hpp>

namespace IRShapeDebug {

namespace {
constexpr Color kPortraitSubjectColor{80, 120, 240, 255};
constexpr Color kPortraitDecoyColor{240, 160, 70, 255};
constexpr Color kPortraitCoarseColor{220, 150, 70, 255};
constexpr float kPortraitZoom = 16.0f;
constexpr vec3 kPortraitSunDirection = vec3(-0.42f, -0.60f, -0.55f);
constexpr float kPortraitSunAmbient = 0.30f;
constexpr const char *kCanvasImageLayerName = "canvasImageSample";
constexpr int kCanvasImageCubeSize = 24;
constexpr const char *kFramebufferImageLayerName = "framebufferImageSample";
constexpr const char *kFramebufferImageDetailPath = "data/shape_debug/framebuffer_image_sample.png";
constexpr int kFramebufferImageCubeSize = 40;
} // namespace

void SceneBuilder::initVoxelTextSampleScene() {
    IR_LOG_INFO("--- GUI voxel text sample scene ---");
    using IRRender::VoxelTextFacing;
    constexpr int kLeft = 8;
    constexpr int kGap = 8;
    const auto line = [](const char *text, ivec2 pos, const C_TextStyle &style) {
        IREntity::createEntity(C_TextSegment{text}, C_GuiPosition{pos}, C_GuiElement{}, style);
        return pos.y + IRRender::voxelGlyphBoxSize(style.voxel_).y + kGap;
    };
    int y = kLeft;
    y = line(
        "IRREDEN",
        ivec2(kLeft, y),
        C_TextStyle::voxel(IRRender::shadedVoxelFaceColors(Color{235, 200, 90, 255}), 2)
    );
    // Explicit faces: X red, Y green, Z blue, so each face's role reads off
    // the capture.
    const IRRender::VoxelFaceColors rgb{
        Color{220, 60, 60, 255},
        Color{60, 200, 80, 255},
        Color{70, 110, 235, 255},
    };
    line("XFACE", ivec2(kLeft, y), C_TextStyle::voxel(rgb, 2, VoxelTextFacing::X_FACE, 2));
    y = line(
        "YFACE",
        ivec2(kLeft + 128, y),
        C_TextStyle::voxel(rgb, 2, VoxelTextFacing::Y_FACE, 2)
    );
    y = line(
        "GUI TEXT 0123",
        ivec2(kLeft, y),
        C_TextStyle::voxel(IRRender::shadedVoxelFaceColors(Color{110, 200, 235, 255}), 1)
    );
    C_TextStyle centred = C_TextStyle::voxel(rgb, 1, VoxelTextFacing::CAMERA, 2);
    centred.alignH_ = TextAlignH::CENTER;
    centred.boxWidth_ = 256;
    line("CENTRED\nDEPTH 2", ivec2(kLeft, y), centred);
}

// The --canvas-image-sample scene (see kCanvasImageSampleShots).
void SceneBuilder::buildCanvasImageSampleScene() {
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{
            ivec3(kCanvasImageCubeSize),
            Color{200, 205, 215, 255},
            IRComponents::EntityAnchor::CENTER
        }
    );
    m_state.canvasImageLayer_ = IRPrefab::CanvasDraw::createLayer(kCanvasImageLayerName);
    m_state.canvasImageHandle_ = IRPrefab::CanvasDraw::loadImage(m_state.canvasImagePath_);
    IR_ASSERT(
        m_state.canvasImageHandle_ != IRPrefab::CanvasDraw::kInvalidImage,
        "the canvas image sample needs {}",
        m_state.canvasImagePath_
    );
}

// One frame of the --canvas-image-sample layer; re-issued every frame.
void SceneBuilder::queueCanvasImageSample() {
    namespace Draw = IRPrefab::CanvasDraw;
    constexpr int kGap = 12;
    constexpr int kTileCount = 5;
    constexpr int kLabelHeight = 14;
    const ivec2 canvas = IREntity::getComponent<C_SizeTriangles>(m_state.canvasImageLayer_).size_;
    // A canvas texel is two pixels wide and one tall, so a w x 4w/3 box
    // shows a 3:2 image undistorted.
    const int tileWidth = (canvas.x - (kTileCount + 1) * kGap) / kTileCount;
    const ivec2 tile(tileWidth, tileWidth * 4 / 3);
    const float phase = static_cast<float>(m_state.canvasImageFrame_++) * 0.03f;

    // Centred on the canvas, where the world origin's cube projects. Queued
    // first, so every draw that meets it paints over it.
    const int top = kGap + tile.y + kLabelHeight + kGap;
    const int backdropHeight = 2 * (canvas.y / 2 - top);
    ivec2 backdrop(backdropHeight * 3 / 4, backdropHeight);
    ivec2 backdropPos = (canvas - backdrop) / 2;
    Draw::ImageOptions backdropOptions;
    if (m_state.canvasImagePan_) {
        // A window between the whole image and 60% of it, wandering.
        const float span = 0.8f + 0.2f * IRMath::cos(phase);
        const vec2 origin =
            (1.0f - span) *
            (vec2(0.5f) + 0.5f * vec2(IRMath::sin(phase * 1.3f), IRMath::cos(phase)));
        backdropOptions.uvRect_ = vec4(origin, origin + vec2(span));
        backdrop = canvas;
        backdropPos = ivec2(0);
    }
    Draw::queueImage(
        m_state.canvasImageLayer_,
        m_state.canvasImageHandle_,
        backdropPos,
        backdrop,
        backdropOptions,
        Draw::kDepthBehind
    );

    struct Tile {
        const char *label_;
        Draw::ImageOptions options_;
    };
    const Tile tiles[kTileCount] = {
        {"FULL", {}},
        {"CROP", {.uvRect_ = vec4(0.12f, 0.2f, 0.52f, 0.6f)}},
        {"CELL 4", {.cell_ = 4}},
        {"CELL 12", {.cell_ = 12}},
        {"POSTER", {.tint_ = Color{255, 170, 90, 255}, .levels_ = 4}},
    };
    for (int i = 0; i < kTileCount; ++i) {
        const ivec2 pos(kGap + i * (tile.x + kGap), kGap);
        Draw::queueImage(
            m_state.canvasImageLayer_,
            m_state.canvasImageHandle_,
            pos,
            tile,
            tiles[i].options_,
            Draw::kDepthFront
        );
        Draw::queueText(
            m_state.canvasImageLayer_,
            tiles[i].label_,
            ivec2(pos.x, pos.y + tile.y + 4),
            {},
            Draw::kDepthFront
        );
    }

    const ivec2 centre = canvas / 2;
    Draw::queueImage(
        m_state.canvasImageLayer_,
        m_state.canvasImageHandle_,
        centre + ivec2(tile.x / 2, tile.y / 3),
        tile,
        {.cell_ = 2, .tint_ = Color{150, 220, 255, 255}},
        Draw::kDepthFront
    );
    Draw::VoxelTextOptions title;
    title.faces_ = IRRender::shadedVoxelFaceColors(Color{235, 200, 90, 255});
    title.style_ = {3, 2, IRRender::VoxelTextFacing::CAMERA};
    title.alignH_ = TextAlignH::CENTER;
    title.boxWidth_ = canvas.x;
    Draw::queueVoxelText(
        m_state.canvasImageLayer_,
        "IN FRONT",
        ivec2(0, centre.y - 12),
        title,
        Draw::kDepthFront
    );
}

// The --framebuffer-image-sample scene (see kFramebufferImageSampleShots).
void SceneBuilder::buildFramebufferImageSampleScene() {
    namespace Draw = IRPrefab::CanvasDraw;
    IREntity::createEntity(
        C_LocalTransform{vec3(0.0f)},
        C_VoxelSetNew{
            ivec3(kFramebufferImageCubeSize),
            Color{200, 205, 215, 255},
            IRComponents::EntityAnchor::CENTER
        }
    );
    m_state.framebufferImageLayer_ = Draw::createLayer(kFramebufferImageLayerName);
    m_state.framebufferImageDetail_ = Draw::loadImage(kFramebufferImageDetailPath);
    m_state.framebufferImageColour_ = Draw::loadImage(m_state.canvasImagePath_);
    IR_ASSERT(
        m_state.framebufferImageDetail_ != Draw::kInvalidImage &&
            m_state.framebufferImageColour_ != Draw::kInvalidImage,
        "the framebuffer image sample needs {} and {}",
        kFramebufferImageDetailPath,
        m_state.canvasImagePath_
    );
}

// One frame of the --framebuffer-image-sample draws, or of the
// --image-rotation-sample draws that take their place; re-issued every frame.
void SceneBuilder::queueFramebufferImageSample() {
    namespace Draw = IRPrefab::CanvasDraw;
    if (m_state.scene_ == Scene::IMAGE_ROTATION_SAMPLE) {
        queueImageRotationSample();
        return;
    }
    constexpr int kGap = 12;
    constexpr int kLabelGap = 4;
    const ivec2 framebuffer = Draw::framebufferSize();
    // A layer texel is two framebuffer pixels wide and one tall.
    const auto texel = [](ivec2 pixel) { return ivec2(pixel.x / 2, pixel.y); };
    const auto label = [&texel,
                        this](const char *text, ivec2 pixel, int distance, int fontSize = 1) {
        Draw::TextOptions options;
        options.fontSize_ = fontSize;
        Draw::queueText(m_state.framebufferImageLayer_, text, texel(pixel), options, distance);
    };

    // One framebuffer pixel per image pixel on both paths.
    const ivec2 detail = Draw::imageSize(m_state.framebufferImageDetail_);
    const ivec2 canvasPos(kGap, kGap);
    const ivec2 framebufferPos(canvasPos.x + detail.x + kGap, kGap);
    Draw::queueImage(
        m_state.framebufferImageLayer_,
        m_state.framebufferImageDetail_,
        texel(canvasPos),
        texel(detail),
        {},
        Draw::kDepthFront
    );
    Draw::queueFramebufferImage(
        m_state.framebufferImageDetail_,
        framebufferPos,
        detail,
        {},
        Draw::kDepthFront
    );
    label("CANVAS", canvasPos + ivec2(0, detail.y + kLabelGap), Draw::kDepthFront);
    label("FRAMEBUFFER", framebufferPos + ivec2(0, detail.y + kLabelGap), Draw::kDepthFront);

    struct Tile {
        const char *label_;
        Draw::ImageOptions options_;
    };
    const Tile tiles[] = {
        {"CELL 6", {.cell_ = 6}},
        {"POSTER", {.levels_ = 4}},
        {"TINT", {.tint_ = Color{255, 170, 90, 255}}},
    };
    const ivec2 tile(240, 160);
    ivec2 tilePos(framebufferPos.x + detail.x + 2 * kGap, kGap);
    for (const Tile &entry : tiles) {
        Draw::queueFramebufferImage(
            m_state.framebufferImageColour_,
            tilePos,
            tile,
            entry.options_,
            Draw::kDepthFront
        );
        label(entry.label_, tilePos + ivec2(0, tile.y + kLabelGap), Draw::kDepthFront);
        tilePos.x += tile.x + kGap;
    }

    // Around the framebuffer's centre, where the world origin's cube projects.
    const ivec2 centre = framebuffer / 2;
    const ivec2 backdrop(540, 360);
    const ivec2 backdropPos = centre - ivec2(backdrop.x / 2, 160);
    Draw::queueFramebufferImage(
        m_state.framebufferImageColour_,
        backdropPos,
        backdrop,
        {},
        Draw::kDepthBehind
    );
    label("TEXT OVER", backdropPos + ivec2(24, 290), Draw::kDepthBehind, 2);

    const ivec2 inset(180, 120);
    const ivec2 insetPos = centre + ivec2(20, 10);
    Draw::queueFramebufferImage(
        m_state.framebufferImageColour_,
        insetPos,
        inset,
        {.uvRect_ = vec4(0.12f, 0.2f, 0.52f, 0.6f)},
        Draw::kDepthFront
    );
    Draw::queueFramebufferImage(
        m_state.framebufferImageColour_,
        insetPos + ivec2(100, 70),
        inset,
        {.tint_ = Color{150, 220, 255, 255}},
        Draw::kDepthFront
    );
    label("FRONT", insetPos + ivec2(6, 4), Draw::kDepthFront);
}

// One frame of the --image-rotation-sample draws; re-issued every frame.
void SceneBuilder::queueImageRotationSample() {
    namespace Draw = IRPrefab::CanvasDraw;
    const ivec2 framebuffer = Draw::framebufferSize();
    // A layer texel is two framebuffer pixels wide and one tall.
    const auto texel = [](ivec2 pixel) { return ivec2(pixel.x / 2, pixel.y); };
    const auto label = [&texel, this](const char *text, ivec2 pixel) {
        Draw::queueText(m_state.framebufferImageLayer_, text, texel(pixel), {}, Draw::kDepthFront);
    };

    struct Tile {
        const char *label_;
        Draw::ImageOptions options_;
    };
    const Tile tiles[] = {
        {"BACK 0.5", {.rotation_ = -0.5f}},
        {"0.79", {.rotation_ = 0.25f * IRMath::kPi}},
        {"0.2", {.rotation_ = 0.2f}},
        {"0.35 CELL 6", {.cell_ = 6, .rotation_ = 0.35f}},
        {"1.57 CROP", {.uvRect_ = vec4(0.12f, 0.2f, 0.52f, 0.6f), .rotation_ = IRMath::kHalfPi}},
    };
    // The box in framebuffer pixels, the column pitch, and how far a box
    // turned to its diagonal reaches from its centre.
    const ivec2 tile(180, 120);
    constexpr int kPitch = 250;
    constexpr int kFirstColumn = 140;
    constexpr int kReach = 118;
    const int canvasRow = kReach + 12;
    const int framebufferRow = framebuffer.y - kReach - 4;
    label("CANVAS", ivec2(12, canvasRow - kReach));
    label("FRAMEBUFFER", ivec2(12, framebufferRow - kReach));
    int column = kFirstColumn;
    for (const Tile &entry : tiles) {
        Draw::queueImage(
            m_state.framebufferImageLayer_,
            m_state.framebufferImageColour_,
            texel(ivec2(column, canvasRow) - tile / 2),
            texel(tile),
            entry.options_,
            Draw::kDepthFront
        );
        Draw::queueFramebufferImage(
            m_state.framebufferImageColour_,
            ivec2(column, framebufferRow) - tile / 2,
            tile,
            entry.options_,
            Draw::kDepthFront
        );
        label(entry.label_, ivec2(column - tile.x / 2, canvasRow + kReach - 8));
        column += kPitch;
    }

    // Around the framebuffer's centre, where the world origin's cube projects.
    struct Overlap {
        ivec2 offset_;
        float rotation_;
    };
    const Overlap overlaps[] = {
        {ivec2(-70, -8), -0.3f},
        {ivec2(0, 16), 0.12f},
        {ivec2(56, 38), 0.45f},
    };
    const ivec2 box(210, 140);
    for (const Overlap &entry : overlaps) {
        Draw::queueFramebufferImage(
            m_state.framebufferImageColour_,
            framebuffer / 2 + entry.offset_ - box / 2,
            box,
            {.rotation_ = entry.rotation_},
            Draw::kDepthBehind
        );
    }
}

// The --text-size-sample scene (see kTextSizeSampleShots).
void SceneBuilder::initTextSizeSampleScene() {
    IRPrefab::Widget::defaultTheme().font_ = IRRender::kInvalidFontId;
    IR_LOG_INFO("--- GUI text-size sample scene ---");
    // The 63 characters both sets cover, 21 per line.
    constexpr const char *kCharacterSheet = "ABCDEFGHIJKLMNOPQRSTU\n"
                                            "VWXYZ0123456789.,:;!?\n"
                                            "-_/\\()[]=+@#*% |<>~'\"";
    constexpr int kTop = 8;
    constexpr int kGap = 6;
    constexpr int kWidgetWidth = 120;
    struct Column {
        IRRender::TextSize size_;
        int x_;
    };
    for (const Column column :
         {Column{IRRender::TextSize::LARGE, 8}, Column{IRRender::TextSize::SMALL, 192}}) {
        const IRRender::TextSize size = column.size_;
        const int stepY = IRPrefab::Text::lineHeight({size});
        IREntity::createEntity(
            C_TextSegment{kCharacterSheet},
            C_GuiPosition{column.x_, kTop},
            C_GuiElement{},
            C_TextStyle{IRColors::kWhite, 0, TextAlignH::LEFT, TextAlignV::TOP, 0, 0, 1, size}
        );
        int y = kTop + 3 * stepY + kGap;
        IRPrefab::Widget::makeLabel(ivec2(column.x_, y), "LABEL 0.50", Color{0, 0, 0, 0}, size);
        y += stepY + kGap;
        const int rowHeight = stepY + 4;
        IRPrefab::Widget::makeButton(ivec2(column.x_, y), ivec2(72, rowHeight), "BUTTON", size);
        y += rowHeight + kGap;
        IRPrefab::Widget::makeSlider(
            ivec2(column.x_, y),
            ivec2(kWidgetWidth, stepY + 8),
            "GAIN",
            0.0f,
            1.0f,
            0.25f,
            size
        );
        y += stepY + 8 + kGap;
        IRPrefab::Widget::makeCheckbox(
            ivec2(column.x_, y),
            ivec2(kWidgetWidth, rowHeight),
            "LOCK",
            true,
            size
        );
        y += rowHeight + kGap;
        const EntityId dropdown = IRPrefab::Widget::makeDropdown(
            ivec2(column.x_, y),
            ivec2(kWidgetWidth, rowHeight),
            {"RAMP", "TRIANGLE", "SINE"},
            1,
            rowHeight,
            size
        );
        IREntity::getComponent<C_WidgetDropdown>(dropdown).isOpen_ = true;
    }
}

// The --viewport-portrait scene (see kViewportPortraitShots).
void SceneBuilder::buildViewportPortraitScene() {
    EntityId subject = IREntity::kNullEntity;
    EntityId fineVariant = IREntity::kNullEntity;
    if (m_state.viewportLodSwap_) {
        const LodVariantPair pair =
            spawnLodVariantPair(4, kPortraitCoarseColor, 4, kPortraitSubjectColor);
        subject = pair.coarse_;
        fineVariant = pair.fine_;
    } else {
        subject = IREntity::createEntity(
            C_LocalTransform{vec3(0.0f)},
            C_VoxelSetNew{ivec3(4), kPortraitSubjectColor, true}
        );
    }
    IREntity::createEntity(
        C_LocalTransform{vec3(12.0f, -12.0f, 0.0f)},
        C_VoxelSetNew{ivec3(4), kPortraitDecoyColor, true}
    );

    // Right third of the screen, in GUI trixels whatever the GUI scale.
    const ivec2 guiSize = IREntity::getComponent<C_SizeTriangles>(IRRender::getCanvas("gui")).size_;
    IRPrefab::Viewport::Desc desc{};
    desc.rectOrigin_ = ivec2(guiSize.x * 5 / 8, guiSize.y / 4);
    desc.rectSize_ = ivec2(guiSize.x / 4, guiSize.y / 2);
    desc.zoom_ = kPortraitZoom;
    desc.yawRadians_ = IREngine::args().getFloat("--viewport-yaw");
    const EntityId viewport = IRPrefab::Viewport::create(desc, "portrait");
    IRPrefab::Viewport::setSubject(viewport, subject);
    if (fineVariant != IREntity::kNullEntity) {
        IREntity::setComponent(fineVariant, IRComponents::C_ViewportSubject{viewport});
    }
    IR_LOG_INFO(
        "Viewport-portrait: subject={} viewport={} rect=({},{} {}x{}) of gui {}x{} zoom={} yaw={}",
        subject,
        viewport,
        desc.rectOrigin_.x,
        desc.rectOrigin_.y,
        desc.rectSize_.x,
        desc.rectSize_.y,
        guiSize.x,
        guiSize.y,
        desc.zoom_,
        desc.yawRadians_
    );
}

// Every capturing glitch mode adds a cube that steps one voxel per engine
// tick, so a held band shows it where the history snapshot caught it, and the
// sentinel sprite drawn after the pass.
void SceneBuilder::initGlitchFixture() {
    using IRShapeDebug::GlitchFixture;
    if (m_state.glitchMode_ == GlitchFixture::Mode::NONE) {
        return;
    }
    IRPrefab::Glitch::setState(GlitchFixture::state(m_state.glitchMode_));
    if (m_state.glitchMode_ == GlitchFixture::Mode::STANDARD_OFF) {
        return;
    }
    const IREntity::EntityId mover = GlitchFixture::spawnMover();
    GlitchFixture::spawnSentinel();
    IRSystem::insertIntoPipelineBefore(
        IRTime::Events::RENDER,
        IRSystem::createFrameSystem(
            "ShapeDebugGlitchMover",
            [mover]() {
                IREntity::getComponent<C_LocalTransform>(mover).translation_ =
                    GlitchFixture::moverPosition();
            }
        ),
        IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1)
    );
}

void SceneBuilder::initPostEffectsFixture() {
    using IRShapeDebug::PostEffectsFixture;
    if (m_state.postEffectsMode_ == PostEffectsFixture::Mode::NONE) {
        return;
    }
    IRPrefab::PostEffects::setState(PostEffectsFixture::state(m_state.postEffectsMode_));
}

// Every capturing subject mode adds two striped voxel subjects (eight for
// `all`) and a RENDER controller ahead of the voxel raster that poses and
// configures them each tick.
void SceneBuilder::initGlitchSubjectFixture() {
    using IRShapeDebug::GlitchSubjectFixture;
    if (!m_state.glitchSubject_.captures()) {
        return;
    }
    IRPrefab::Glitch::setState(GlitchSubjectFixture::clockState(m_state.glitchSubject_.mode_));
    m_state.glitchSubject_.spawn();
    for (int i = 0; i < m_state.glitchSubject_.subjectCount_; ++i) {
        IRPrefab::Glitch::setSubject(
            m_state.glitchSubject_.subjects_[static_cast<std::size_t>(i)],
            GlitchSubjectFixture::inactive()
        );
    }
    IRSystem::insertIntoPipelineBefore(
        IRTime::Events::RENDER,
        IRSystem::createFrameSystem(
            "ShapeDebugGlitchSubjectControl",
            [state = &m_state]() { state->glitchSubject_.controlFrame(); }
        ),
        IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1)
    );
}

// Checker palette: four colours on the plane r + g + b = 380, indexed by the
// voxel's x and y parity. Every other owner and the black background sits at
// least 50 off that plane.
constexpr std::array<Color, 4> kGatherFilterChecker{{
    Color{200, 60, 120, 255},
    Color{60, 200, 120, 255},
    Color{120, 60, 200, 255},
    Color{60, 120, 200, 255},
}};
constexpr ivec3 kGatherFilterBodySize = ivec3(16, 16, 2);
// One step along (-1, +1, 0) moves two iso columns at a constant iso row.
constexpr vec3 kGatherFilterColumn = vec3(-1.0f, 1.0f, 0.0f);

void SceneBuilder::initGatherFilterFixture() {
    using IRComponents::RotationMode;
    IR_LOG_INFO("--- Gather-filter fixture scene ---");
    const vec3 bodyRow = kZoomCalibrationBoxWorld + vec3(0.0f, 0.0f, 6.0f);
    const std::array<RotationMode, 3> presentations{
        RotationMode::GRID,
        RotationMode::DETACHED,
        RotationMode::DETACHED_REVOXELIZE
    };
    for (std::size_t index = 0; index < presentations.size(); ++index) {
        const float column = (static_cast<float>(index) - 1.0f) * 22.0f;
        const EntityId body = IREntity::createEntity(
            C_LocalTransform{bodyRow + kGatherFilterColumn * column},
            C_VoxelSetNew{kGatherFilterBodySize, kGatherFilterChecker[0], EntityAnchor::CENTER}
        );
        IREntity::getComponent<C_VoxelSetNew>(body).editVoxels([](int, C_Voxel &voxel, vec3 p) {
            const int x = static_cast<int>(IRMath::floor(p.x));
            const int y = static_cast<int>(IRMath::floor(p.y));
            voxel.color_ = kGatherFilterChecker[(x & 1) + 2 * (y & 1)];
        });
        if (presentations[index] != RotationMode::GRID) {
            IRPrefab::RotationMode::setMode(body, presentations[index]);
        }
    }
    const vec3 propRow = bodyRow + vec3(0.0f, 0.0f, -30.0f);
    createSDFShape(
        propRow + kGatherFilterColumn * -22.0f,
        IRRender::ShapeType::BOX,
        vec4(12.0f, 12.0f, 6.0f, 0.0f),
        Color{20, 60, 120, 255}
    );
    // Two flat-colour boxes sharing a face: the touching-owner boundary.
    IREntity::createEntity(
        C_LocalTransform{propRow + kGatherFilterColumn * -4.0f},
        C_VoxelSetNew{ivec3(6), Color{250, 40, 40, 255}, EntityAnchor::CORNER}
    );
    IREntity::createEntity(
        C_LocalTransform{propRow + kGatherFilterColumn * -4.0f + vec3(6.0f, 0.0f, 0.0f)},
        C_VoxelSetNew{ivec3(6), Color{40, 250, 40, 255}, EntityAnchor::CORNER}
    );
    // The one-cell silhouette.
    IREntity::createEntity(
        C_LocalTransform{propRow + kGatherFilterColumn * 10.0f},
        C_VoxelSetNew{ivec3(1), Color{250, 250, 0, 255}, EntityAnchor::CORNER}
    );
    // A one-voxel-thick bar turned off the lattice: the thin detached child.
    const EntityId bar = IREntity::createEntity(
        C_LocalTransform{
            propRow + kGatherFilterColumn * 22.0f,
            IRMath::quatAxisAngle(vec3(0.0f, 0.0f, 1.0f), IRMath::kPi / 6.0f)
        },
        C_VoxelSetNew{ivec3(14, 1, 1), Color{255, 255, 255, 255}, EntityAnchor::CENTER}
    );
    IRPrefab::RotationMode::setMode(bar, RotationMode::DETACHED);
    // Detached canvases need the main canvas's lighting resources bound; the
    // UNLIT overlay then passes every albedo through unmodulated.
    setupCanvasLighting();
    IRRender::setAOEnabled(false);
    IRRender::setSunShadowsEnabled(false);
    IRRender::setDebugOverlay(IRRender::DebugOverlayMode::UNLIT);
    // The sweep shots set this pose per capture; a profile run keeps it.
    IRRender::setCameraPosition2DIso(kZoomCalibrationCamera);
}

namespace {
void addNativeTextRun(const char *text, int y, int sizePx) {
    const auto font = IRPrefab::Text::builtinFont();
    IR_ASSERT(font != 0, "Native text sample requires the bundled font");
    const ivec2 center =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui")).size_ / 2;
    C_TextStyle style;
    style.font_ = font;
    style.sizePx_ = sizePx;
    IREntity::createEntity(
        C_TextSegment{text},
        C_GuiPosition{center.x - 80, center.y + y},
        C_GuiElement{},
        style
    );
}
} // namespace

void SceneBuilder::initNativeTextSampleScene() {
    addNativeTextRun("Agjp 0159 ->", -80, 12);
    addNativeTextRun("Agjp 0159 ->", -40, 24);
    addNativeTextRun(kNativeTextHiddenRun, 40, kNativeTextHiddenSizePx);
}

void addNativeTextStrikeSample(int sizePx) {
    addNativeTextRun("Agjp 0159 ->", -140, sizePx);
}

void SceneBuilder::initNativeTextFallbackScene() {
    std::string error;
    const auto bitmapFirst =
        IRPrefab::Text::loadFont("data/shape_debug/native_text_fallback.irfont", error);
    IR_ASSERT(bitmapFirst != 0, "Native fallback sample requires the bitmap-first family");
    const auto outlineFirst =
        IRPrefab::Text::loadFont("data/shape_debug/proggy_clean/proggy_clean.irfont", error);
    IR_ASSERT(outlineFirst != 0, "Native fallback sample requires the outline-first family");
    const ivec2 center =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getCanvas("gui")).size_ / 2;
    const auto add = [&](const char *text, ivec2 pos, IRRender::FontId font) {
        C_TextStyle style;
        style.font_ = font;
        style.sizePx_ = 16;
        IREntity::createEntity(
            C_TextSegment{text},
            C_GuiPosition{pos.x, pos.y},
            C_GuiElement{},
            style
        );
    };
    add("Irreden Mono + outline: Caf\xc3\xa9", center + ivec2(-100, -30), bitmapFirst);
    add("Outline + Irreden Mono: -> \xe2\x86\x92", center + ivec2(-100, 10), outlineFirst);
}

void SceneBuilder::initCanvasImageSampleScene() {
    IR_LOG_INFO("--- Canvas image sample scene ---");
    buildCanvasImageSampleScene();
    setupCanvasLighting();
}

void SceneBuilder::initFramebufferImageSampleScene() {
    IR_LOG_INFO("--- Framebuffer image sample scene ---");
    buildFramebufferImageSampleScene();
    setupCanvasLighting();
}

void SceneBuilder::initViewportPortraitScene() {
    IR_LOG_INFO("--- Secondary-viewport portrait fixture scene ---");
    buildViewportPortraitScene();
    setupCanvasLighting();
    IRRender::setSunDirection(kPortraitSunDirection);
    IRRender::setSunAmbient(kPortraitSunAmbient);
}

void SceneBuilder::initZoomCalibrationScene() {
    if (m_state.gatherFilterFixture_) {
        initGatherFilterFixture();
        return;
    }
    // No setupCanvasLighting: the cube keeps its flat albedo, so the metric can
    // pick the silhouette out by exact colour.
    IR_LOG_INFO("--- Continuous-zoom calibration scene ---");
    IREntity::createEntity(
        C_LocalTransform{kZoomCalibrationBoxWorld},
        C_VoxelSetNew{
            kZoomCalibrationBoxSize,
            kZoomCalibrationColor,
            IRComponents::EntityAnchor::CORNER
        }
    );
}

} // namespace IRShapeDebug
