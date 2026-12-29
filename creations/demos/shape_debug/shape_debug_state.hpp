#ifndef SHAPE_DEBUG_STATE_H
#define SHAPE_DEBUG_STATE_H

#include "glitch_fixture.hpp"
#include "glitch_subject_fixture.hpp"
#include "lod_scene.hpp"
#include "lod_zoom_profile_scene.hpp"
#include "post_effects_fixture.hpp"
#include "recorder_frame_fixture.hpp"
#include "sdf_voxel_scene.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/render/canvas_draw.hpp>
#include <irreden/render/gui_test_assertions.hpp>
#include <irreden/script/lua_script.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace IRShapeDebug {

enum class Scene {
    DEFAULT,
    ROTATION_PICK,
    SDF_VOXEL,
    MOVING_CASTER,
    VOXEL_ENTITY_CUBE,
    NATIVE_TEXT_SAMPLE,
    NATIVE_TEXT_FALLBACK,
    TEXT_SIZE_SAMPLE,
    VOXEL_TEXT_SAMPLE,
    CANVAS_IMAGE_SAMPLE,
    FRAMEBUFFER_IMAGE_SAMPLE,
    IMAGE_ROTATION_SAMPLE,
    VIEWPORT_PORTRAIT,
    AO_CONTACT_PROBE,
    CULL_EVICT_TEST,
    LOD_SCENE,
    LOD_ZOOM_PROFILE,
    LOD_DENSE_SWAP,
    LOAD_PREFAB,
    PIVOT_VERIFY,
    // One unlit cube whose vertical silhouette edges sit a whole number of iso
    // cells from the view centre at the calibration camera. Its flat albedo and
    // empty background make exact-colour silhouette metrics deterministic.
    ZOOM_CALIBRATION,
    // The ZOOM_CALIBRATION cube under the --zoom-sweep shot table.
    ZOOM_SWEEP,
    PIVOT_FOCUS_DEMO,
    // One voxel cube routed through the GPU voxel-position prepass with a fixed
    // 45-degree rotation, proving that prepass applied modelToWorld.
    GPU_VOXEL_SMOKE,
    // The default scene under the headless help-overlay GUI test.
    GUI_TEST,
    // The default scene under fractional-zoom picking on the continuous policy.
    CONTINUOUS_ZOOM_GUI_TEST,
};

enum class PivotVerifyBlock {
    OFF,
    FOCUS_CTR,
    FOCUS_OFF,
    CENTER_COLUMN,
    CENTER_DEPTH,
    BACKGROUND_CENTER,
    CENTER_AXIS,
    CURSOR_LATCH,
    ACQUIRE_CONTINUITY,
};

enum class RotationPickMode { OFF, GUI, SWEEP, TIE, CUBE };

enum class SdfVoxelMode { OFF, DIRECT, BAKED };

struct LateCameraWriteState {
    int frame_ = 0;
    int writes_ = 0;
    bool wroteThisFrame_ = false;
    int expectedStandDown_ = 0;
    int failures_ = 0;
    bool latched_ = false;
    bool refilled_ = false;
    bool relatched_ = false;
};

// What the crosshair ray of one frame meets first: a carved probe cell, and
// where the ray enters it.
struct PivotCrosshairHit {
    // Per-axis sources key a fragment near the cell center.
    vec3 cellCenter_ = vec3(0.0f);
    // The visible surface where the ray enters the cell; a cardinal target.
    vec3 entry_ = vec3(0.0f);
};

// What the rays through one pixel's footprint meet: the crosshair ray and its
// eight one-game-pixel neighbours.
struct PivotCrosshairFootprint {
    std::optional<PivotCrosshairHit> center_;
    // Distinct centers of the first cell each footprint ray enters.
    std::vector<vec3> cellCenters_;
    // The footprint disagrees with the center ray, so report but do not grade.
    bool grazes_ = false;
};

// Per-gesture oracle state carried between captures: the previous settled
// frame and the target a gesture beginning there must acquire.
struct PivotGestureOracle {
    bool hasPrevious_ = false;
    // Camera yaw of the first frame, used as shot zero's comparison pose.
    float startYaw_ = 0.0f;
    float yaw_ = 0.0f;
    vec2 cameraIso_ = vec2(0.0f);
    vec3 derived_ = vec3(0.0f);
    // Previous-frame source, classification, and bound for the acquisition.
    vec2 sourceIso_ = vec2(0.0f);
    PivotCrosshairFootprint sourceFootprint_;
    bool sourceCardinal_ = false;
    float sourceTolerance_ = 0.0f;
    // Frames where the latch moved while camera pan and zoom held.
    int latchMoves_ = 0;
    bool hasFrame_ = false;
    vec3 frameFocus_ = vec3(0.0f);
    vec2 frameCameraIso_ = vec2(0.0f);
    vec2 frameZoom_ = vec2(0.0f);
};

// One runtime-aimed left click: MOVE establishes hover, then PRESS/RELEASE
// carry the same position through the widget state machine.
struct ClickTriple {
    IRVideo::GuiInputEvent events_[3]{
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {1,
         IRVideo::GuiInputEvent::Type::PRESS,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonLeft},
        {2,
         IRVideo::GuiInputEvent::Type::RELEASE,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonLeft},
    };

    void aimAt(IRMath::ivec2 screenPx);
};

// Cursor-to-pixel oracle tying GUI hit testing to the pixels actually drawn.
struct HoverPixelOracle {
    IRVideo::GuiInputEvent awayEvents_[1]{
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(1)},
    };
    IRVideo::GuiInputEvent hoverEvents_[1]{
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
    };
    bool idleSampled_ = false;
    Color idle_{};
};

// Native widgets exist for the whole run but are shown only during their shots;
// the dropdown strip covers coveredLabels_ and hiddenLabel_ tests visibility.
struct NativeWidgetFixture {
    IREntity::EntityId dropdown_ = IREntity::kNullEntity;
    IREntity::EntityId coveredLabels_[2]{IREntity::kNullEntity, IREntity::kNullEntity};
    IREntity::EntityId hiddenLabel_ = IREntity::kNullEntity;
    IREntity::EntityId textInput_ = IREntity::kNullEntity;
    ClickTriple openClick_;
    ClickTriple closeClick_;
    // A click to focus the text input, then three typed keys.
    IRVideo::GuiInputEvent typeEvents_[9]{
        {0, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {1,
         IRVideo::GuiInputEvent::Type::PRESS,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonLeft},
        {2,
         IRVideo::GuiInputEvent::Type::RELEASE,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonLeft},
        {4, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonA},
        {5, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonA},
        {6, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonB},
        {7, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonB},
        {8, IRVideo::GuiInputEvent::Type::PRESS, {}, {}, IRInput::kKeyButtonC},
        {9, IRVideo::GuiInputEvent::Type::RELEASE, {}, {}, IRInput::kKeyButtonC},
    };
    static constexpr std::size_t kTypedCharacters = 3;
    bool active_ = false;
    // Screen-text instances with every fixture widget shown.
    std::size_t shownInstances_ = 0;
    // Covered-label pixels in the label colour with the strip closed.
    int closedLabelInk_ = 0;
    // Theme line height at text scale 1, in device pixels and texels.
    int lineHeightPxAtOne_ = 0;
    int lineHeightAtOne_ = 0;
    // Text scale before the text-scale shots drove it.
    int textScaleBefore_ = 0;
};

constexpr vec3 kHoverParityVoxelWorld = vec3(-40.0f, -40.0f, 0.0f);
constexpr vec3 kHoverParityStackedVoxelWorld = vec3(-48.0f, -48.0f, 0.0f);
constexpr vec3 kHoverParityNeighbourOffset = vec3(0.5f, 0.5f, 0.0f);
constexpr float kHoverParityZoom = 16.0f;
constexpr Color kHoverParityColor = Color{240, 200, 60, 255};
constexpr Color kHoverParityNeighbourColor = Color{60, 120, 240, 255};
constexpr float kHoverParityAboveDiagonalZ = -0.625f;
constexpr float kHoverParityBelowDiagonalZ = -0.375f;
constexpr int kHoverParityStableFrames = 3;

// One shot's voxel site, runtime-resolved aim, and entity assertion. MOVE at
// offset 1 lets the frame hook aim under the shot's camera first.
struct HoverParityShot {
    vec3 voxelWorld_;
    float worldZOffset_;
    IRVideo::GuiInputEvent events_[1]{
        {1, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
    };
    IRPrefab::GuiTest::Assertion assertions_[1];
};

constexpr int kNumHoverParityShots = 3;

struct HoverParityFixture {
    IREntity::EntityId voxelEntity_ = IREntity::kNullEntity;
    IREntity::EntityId stackedVoxelEntity_ = IREntity::kNullEntity;
    IREntity::EntityId neighbourEntity_ = IREntity::kNullEntity;
    HoverParityShot shots_[kNumHoverParityShots]{
        {kHoverParityVoxelWorld, kHoverParityAboveDiagonalZ},
        {kHoverParityVoxelWorld, kHoverParityBelowDiagonalZ},
        {kHoverParityStackedVoxelWorld, kHoverParityAboveDiagonalZ},
    };
    IRRender::SubdivisionMode restoreSubdivisionMode_ = IRRender::SubdivisionMode::FULL;
    HoverParityShot subdivided_{kHoverParityVoxelWorld, -0.5f};
    int restoreBase_ = 1;
    bool restoreHighlight_ = false;
    int lastShot_ = -1;
};

struct PresentedPickFixture {
    IRVideo::GuiInputEvent staleEvents_[4]{
        {1, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {4, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {4,
         IRVideo::GuiInputEvent::Type::PRESS,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonLeft},
        {5,
         IRVideo::GuiInputEvent::Type::RELEASE,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonLeft},
    };
    IRVideo::GuiInputEvent delayedPressEvents_[4]{
        {1, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {4, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {5,
         IRVideo::GuiInputEvent::Type::PRESS,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonLeft},
        {6,
         IRVideo::GuiInputEvent::Type::RELEASE,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonLeft},
    };
    IRVideo::GuiInputEvent destroyedEvents_[1]{
        {1, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
    };
    IRPrefab::GuiTest::Assertion currentAssertions_[2];
    IRPrefab::GuiTest::Assertion staleAssertions_[3];
    IRPrefab::GuiTest::Assertion delayedPressAssertions_[3];
    IRPrefab::GuiTest::Assertion destroyedAssertions_[1];
    bool destroyAimed_ = false;
    bool destroyArmed_ = false;
    bool destroyIssued_ = false;
    IREntity::EntityId target_ = IREntity::kNullEntity;
    IREntity::EntityId coveredVoxel_ = IREntity::kNullEntity;
    IREntity::EntityId frontSdf_ = IREntity::kNullEntity;
    bool sourceVerified_ = false;
    bool restoreHighlight_ = false;
    IRRender::SubdivisionMode restoreSubdivision_ = IRRender::SubdivisionMode::FULL;
    ivec2 verifiedPixel_{-1, -1};
    ivec2 clickedPixel_{-1, -1};
    int shotFrame_ = 0;
    IREntity::EntityId clicked_ = IREntity::kNullEntity;
    IREntity::EntityId hovered_ = IREntity::kNullEntity;
    IREntity::EntityId hoveredAtClick_ = IREntity::kNullEntity;
    std::uint64_t staleTicksAtStart_ = 0;
    std::uint64_t clickFrame_ = 0;
    bool staleAtClick_ = false;
    int activeShot_ = -1;
};

struct DragPanShot {
    // Offsets start at 1 so the hook aims under the shot camera before input;
    // release leaves the camera in the pose the settle frames assert.
    IRVideo::GuiInputEvent events_[4]{
        {1, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {2,
         IRVideo::GuiInputEvent::Type::PRESS,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonMiddle},
        {3, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
        {5,
         IRVideo::GuiInputEvent::Type::RELEASE,
         IRMath::ivec2(0),
         vec2(0.0f),
         IRInput::kMouseButtonMiddle},
    };
    IRPrefab::GuiTest::Assertion assertions_[1];
    bool aimed_ = false;
};

constexpr std::array<int, 8> kRotationPickDegrees{20, 0, 70, 90, 160, 180, 250, 270};

struct RotationPickSample {
    int yawDegrees_;
    ivec2 cursor_;
    IREntity::EntityId expected_;
    int group_;
};

struct RotationPickFixture {
    IREntity::EntityId entity_ = IREntity::kNullEntity;
    std::array<IRVideo::GuiTestShot, kRotationPickDegrees.size()> shots_{};
    IRPrefab::GuiTest::Assertion assertion_[1];
    IRPrefab::GuiTest::LatchState latch_;
    IREntity::EntityId nearer_ = IREntity::kNullEntity;
    std::vector<RotationPickSample> samples_;
    std::vector<std::pair<vec3, IREntity::EntityId>> cubeTargets_;
    std::array<int, 4> nearerHits_{};
    std::array<int, 4> fartherHits_{};
    std::array<int, 4> backgroundHits_{};
    std::array<vec3, 4> tiePositions_{};
    int frame_ = -10;
    int hits_ = 0;
    int misses_ = 0;
    int tieGroup_ = -1;
    std::uint64_t sampleFrameId_ = 0;
    int sampleWait_ = 0;
    int maxWait_ = 0;
    int totalWait_ = 0;
    int timeouts_ = 0;
    bool samplePending_ = false;
};

// Whole screen-target RGBA8 readback, rows top-first. A RENDER-tail system
// samples it after every pass that draws to the target.
struct ScreenProbe {
    bool wanted_ = false;
    bool valid_ = false;
    IRMath::ivec2 size_ = IRMath::ivec2(0);
    std::vector<std::uint8_t> rgba_;

    bool contains(IRMath::ivec2 px) const;
    Color at(IRMath::ivec2 px) const;
};

struct ContinuousZoomOffCentreShot {
    IRVideo::GuiInputEvent events_[1]{
        {1, IRVideo::GuiInputEvent::Type::MOVE, IRMath::ivec2(0)},
    };
    IRPrefab::GuiTest::Assertion assertions_[1];
};

struct CullEvictFixture {
    IREntity::EntityId setEntity_ = IREntity::kNullEntity;
    IREntity::EntityId canvasEntity_ = IREntity::kNullEntity;
    int lastShot_ = -1;
    int pose_ = -1;
};

struct ShapeDebugState {
    Scene scene_ = Scene::DEFAULT;
    GlitchFixture::Mode glitchMode_ = GlitchFixture::Mode::NONE;
    GlitchSubjectFixture glitchSubject_;
    PostEffectsFixture::Mode postEffectsMode_ = PostEffectsFixture::Mode::NONE;
    IREntity::EntityId movingCasterEntity_ = IREntity::kNullEntity;
    int autoWarmupFrames_ = 0; // 0 = --auto-screenshot not requested
    int autoRecordFrames_ = 0; // 0 = --auto-record not requested
    bool depthColor_ = false;
    bool checkerboard_ = false; // opt-in via --checkerboard; off by default
    // Sim rate before PAUSE SIMULATION was enabled, restored on unpause.
    float timeScaleBeforePause_ = 1.0f;
    // Explicit enable paired with --no-occlusion-cull for verification.
    bool occlusionCull_ = false;
    // A two-bone bar proving the bone-to-slot seed and joint skin matrices.
    bool skinSmoke_ = false;
    int autoProfileCount_ = 0;
    std::optional<SdfVoxelScene::MemoryWitness> sdfVoxelMemory_;
    SdfVoxelMode sdfVoxelMode_ = SdfVoxelMode::OFF;
    SdfVoxelScene::Pose sdfVoxelPose_ = SdfVoxelScene::Pose::REST;
    SdfVoxelScene::Presentation sdfVoxelPresentation_ = SdfVoxelScene::Presentation::GRID;
    float initialZoom_ = 0.0f; // 0 = use engine default
    float initialYawRadians_ = 0.0f;
    float initialYaw_ = 0.0f;
    bool initialYawSet_ = false;
    // Force the world-origin yaw pivot instead of the camera-center default.
    bool pivotOrigin_ = false;
    IRRender::DebugOverlayMode debugOverlay_ = IRRender::DebugOverlayMode::NONE;
    // DENSE .vxs path; a frame-suffixed path loads and plays all siblings.
    std::string loadVxsPath_;
    // Pin a multi-frame set to N; negative means play back.
    int vxsFrame_ = -1;
    // Loaded frames and the entity whose voxel span they replace.
    std::vector<std::vector<IRComponents::C_Voxel>> vxsFrames_;
    IREntity::EntityId vxsEntity_ = IREntity::kNullEntity;
    // Asset META fps, or the editor default when absent.
    float vxsFps_ = 12.0f;
    // Engine ticks since playback began; intentionally not tick-local static.
    int vxsPlaybackTick_ = 0;
    // Constant live yaw rate; 0 means the flag was not requested.
    float spinYawDegPerSec_ = 0.0f;
    // Auto-screenshot shot count across one full spin.
    int spinYawShotCount_ = 24;
    // Single isolated shape for the temporal-jitter sweep; empty is full scene.
    std::string spinShapeType_;
    bool spinShapeVoxel_ = false;
    // Centered ROI shared by spin shots to keep metric decoding small.
    IRVideo::RoiCrop spinShapeCrop_{};
    // Process-lifetime shot and label storage handed to AutoScreenshotConfig.
    std::vector<IRVideo::AutoScreenshotShot> spinYawShots_;
    std::vector<std::array<char, 32>> spinYawShotLabels_;
    // Frozen-cull live/frozen paired camera sweep.
    bool cullValidate_ = false;
    std::vector<IRVideo::AutoScreenshotShot> cullValidateShots_;
    std::vector<std::array<char, 40>> cullValidateShotLabels_;
    // Off-center pillar yaw sweep with an explicit true-depth pivot focus.
    std::vector<IRVideo::AutoScreenshotShot> pivotFocusShots_;
    std::vector<std::array<char, 40>> pivotFocusShotLabels_;
    // Deterministic rotation-pivot invariance harness; scripts/pivot-verify.py
    // owns the block routing and consumes its focus-assert log lines.
    PivotVerifyBlock pivotVerifyBlock_ = PivotVerifyBlock::OFF;
    // Render the pivot probe through SDF for an A/B with the voxel path.
    bool pivotVerifySdf_ = false;
    std::vector<IRVideo::AutoScreenshotShot> pivotVerifyShots_;
    std::vector<std::array<char, 40>> pivotVerifyShotLabels_;
    RotationPickMode rotationPickMode_ = RotationPickMode::OFF;
    bool rotationPickPassed_ = false;
    // Capture the frame on which each GUI-test shot writes its pose.
    bool capturePoseWriteFrame_ = false;
    // Exercise rejection recovery after a late camera write.
    bool lateCameraWriteTest_ = false;
    LateCameraWriteState lateCameraWrite_;
    LodScene lodSceneState_;
    LodZoomProfileScene lodZoomProfileState_; // --lod-zoom-profile fixture state
    // Co-located coarse/fine variants selected independently by world/viewport.
    bool viewportLodSwap_ = false;
    int textScale_ = -1; // -1 keeps the configured text scale
    ivec2 requestedFramebufferSize_{0};
    // Canvas image fixture; pan mode animates its crop every frame.
    bool canvasImagePan_ = false;
    std::string canvasImagePath_ = "data/shape_debug/canvas_image_sample.png";
    IREntity::EntityId canvasImageLayer_ = IREntity::kNullEntity;
    IRPrefab::CanvasDraw::ImageHandle canvasImageHandle_ = IRPrefab::CanvasDraw::kInvalidImage;
    int canvasImageFrame_ = 0;
    // --recorder-frame-probe state; see recorder_frame_fixture.hpp.
    bool recorderFrameProbe_ = false;
    RecorderFrameFixture recorderFrame_;
    IREntity::EntityId framebufferImageLayer_ = IREntity::kNullEntity;
    IRPrefab::CanvasDraw::ImageHandle framebufferImageDetail_ = IRPrefab::CanvasDraw::kInvalidImage;
    IRPrefab::CanvasDraw::ImageHandle framebufferImageColour_ = IRPrefab::CanvasDraw::kInvalidImage;
    // Prefab manifest path; empty means not requested.
    std::string loadPrefabPath_;
    IRScript::LuaScript *prefabLua_ = nullptr;
    IRScript::LuaScript *settingsLua_ = nullptr;
    std::vector<IRVideo::AutoScreenshotShot> loadPrefabShots_;
    std::vector<std::array<char, 40>> loadPrefabShotLabels_;
    // GUI-test wrappers around pivot shots; both tables must outlive the loop.
    std::vector<IRVideo::GuiTestShot> cursorLatchShots_;
    // View rendered by the first pivot capture, latched as a precondition.
    vec2 pivotFocusAssertCameraIso_ = vec2(0.0f);
    vec2 pivotFocusAssertZoom_ = vec2(0.0f);
    bool hasPivotFocusAssertView_ = false;
    PivotGestureOracle pivotGestureOracle_;
    // Cursor-pivot focus resolved once, mirroring a mouse-down latch.
    vec3 cursorLatchFocus_ = vec3(0.0f);
    bool cursorLatchResolved_ = false;
    // Draw a visible marker at the cursor-latched pivot.
    bool cursorPivotIndicator_ = false;
    IREntity::EntityId cursorLatchIndicator_ = IREntity::kNullEntity;
    // Stable process-lifetime tables for generated pan/yaw/zoom sweeps.
    bool panSweep_ = false;
    std::vector<IRVideo::AutoScreenshotShot> panSweepShots_;
    std::vector<std::array<char, 40>> panSweepShotLabels_;
    bool yawSweep_ = false;
    float yawSweepLo_ = 0.05f;
    float yawSweepHi_ = 0.70f;
    std::vector<IRVideo::AutoScreenshotShot> yawSweepShots_;
    std::vector<std::array<char, 40>> yawSweepShotLabels_;
    bool zoomContinuous_ = false;
    // Mixed presentation fixture proving canvas gather filtering.
    bool gatherFilterFixture_ = false;
    // One-shot CPU/GPU shape sample parity probe.
    bool shapeSampleProbe_ = false;
    bool shapeSampleProbeAttempted_ = false;
    bool shapeSampleProbePassed_ = false;
    ivec2 shapeSampleProbePixel_{-1};
    std::string shapeSampleProbeOutput_;
    float zoomSweepFrom_ = 0.0f;
    float zoomSweepTo_ = 0.0f;
    int zoomSweepCount_ = 0;
    std::vector<IRVideo::AutoScreenshotShot> zoomSweepShots_;
    std::vector<std::array<char, 40>> zoomSweepShotLabels_;
    // Runtime-aimed settings-menu interactions.
    ClickTriple pauseOnClick_;
    ClickTriple pauseOffClick_;
    ClickTriple checkerboardOnClick_;
    ClickTriple luaSettingOnClick_;
    ClickTriple pivotExpandClick_;
    ClickTriple pivotItemClick_;
    ClickTriple overlayExpandClick_;
    ClickTriple overlayItemClick_;
    ClickTriple quitClick_;
    HoverPixelOracle hoverPixel_;
    NativeWidgetFixture nativeWidgets_;
    HoverParityFixture hoverParity_;
    PresentedPickFixture presentedPick_;
    DragPanShot dragPan_;
    RotationPickFixture rotationPick_;
    ScreenProbe screenProbe_;
    bool quitAssertionsEmitted_ = false;
    // Cross-frame assertion latches owned by their GUI-test fixtures.
    IRPrefab::GuiTest::LatchState helpOverlayLatch_;
    ContinuousZoomOffCentreShot continuousOffCentre_;
    IRPrefab::GuiTest::LatchState continuousZoomLatch_;
    CullEvictFixture cullEvict_;
    IRPrefab::GuiTest::LatchState cullEvictLatch_;
};

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_STATE_H
