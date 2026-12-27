#include <irreden/ir_render.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_constants.hpp>

#include <irreden/render/rendering_rm.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/components/component_zoom_level.hpp>
#include <irreden/render/canvas_gather.hpp>
#include <irreden/render/trixel_text.hpp>

namespace IRRender {

RenderingResourceManager *g_renderingResourceManager = nullptr;
RenderingResourceManager &getRenderingResourceManager() {
    IR_ASSERT(g_renderingResourceManager != nullptr, "RenderingResourceManager not initalized");
    return *g_renderingResourceManager;
}

RenderManager *g_renderManager = nullptr;
RenderManager &getRenderManager() {
    IR_ASSERT(g_renderManager != nullptr, "RenderManager not initalized");
    return *g_renderManager;
}

RenderDevice *g_renderDevice = nullptr;
RenderDevice *device() {
    IR_ASSERT(g_renderDevice != nullptr, "RenderDevice not initialized");
    return g_renderDevice;
}

void setDevice(RenderDevice *renderDevice) {
    g_renderDevice = renderDevice;
}

vec2 getCameraPosition2DIso() {
    return getRenderManager().getCameraPosition2DIso();
}
bool isSpatialViewEnabled() {
    return IRPrefab::Camera::isSpatialViewEnabled();
}
vec4 getViewRotation() {
    return IRPrefab::Camera::getViewRotation();
}
vec2 projectWorldToView(vec3 world) {
    if (!isSpatialViewEnabled())
        return IRMath::pos3DtoPos2DIsoYawed(world, IRPrefab::Camera::getYaw());
    return IRMath::projectOrthographic(world, IRMath::orthographicViewBasis(getViewRotation()));
}
float viewDepth(vec3 world) {
    return IRMath::orthographicDepth(world, IRMath::orthographicViewBasis(getViewRotation()));
}
vec3 unprojectView(vec2 iso, float depth) {
    if (!isSpatialViewEnabled())
        return IRMath::isoPixelToPos3DYawed(iso, depth, IRPrefab::Camera::getYaw());
    return IRMath::unprojectOrthographic(
        iso,
        depth,
        IRMath::orthographicViewBasis(getViewRotation())
    );
}
vec2 getEffectiveCameraIso() {
    const vec2 cameraIso = getRenderManager().getCameraPosition2DIso();
    if (getRenderManager().getRotationPivotMode() == RotationPivotMode::ORIGIN) {
        return cameraIso;
    }
    if (isSpatialViewEnabled()) {
        return getRenderManager().getSpatialEffectiveCameraIso();
    }
    // Both CAMERA_CENTER branches pivot about a camera that carries the
    // default pivot's view offset — the residue of re-anchoring the default
    // focus onto a different point of the crosshair ray at non-zero yaw
    // (docs/design/camera-yaw-pivot.md §"Latch policy"). Zero until such an
    // acquisition, so a session that never rotates is byte-identical to ORIGIN
    // at yaw 0; applying it to the explicit branch too keeps an explicit focus
    // set/clear at yaw 0 jump-free.
    const vec2 pivotCameraIso = cameraIso + getRenderManager().getDefaultPivotViewOffsetIso();
    const float visualYaw = IRPrefab::Camera::getYaw();
    if (getRenderManager().hasRotationPivotFocus()) {
        // CAMERA_CENTER with an explicit point of interest pivots Z-yaw about
        // the focus at its TRUE depth so it rotates in place. The
        // drift-cancel offset (`IRMath::cameraYawPivotOffset`) keeps the focus at
        // a constant on-screen position across the yaw sweep.
        return IRMath::cameraYawPivotOffset(
            pivotCameraIso,
            getRenderManager().getRotationPivotFocus(),
            visualYaw
        );
    }
    // CAMERA_CENTER defaults to pivoting Z-yaw about the content under the
    // viewport center, acquired at each rotation start from the surface under
    // the crosshair and held for the gesture, so the scene rotates in place
    // about what the player is looking at (`RenderManager::
    // updateDefaultRotationPivotFocus`). Before the first acquisition the focus
    // is the iso-depth-0 point under the viewport center. Note "iso depth 0" is
    // the plane `x + y + z == 0`, NOT `z == 0`: `isoPixelToPos3D`'s third
    // parameter is an iso depth (ir_math.hpp). `cameraYawPivotOffset` then
    // drift-cancels so screen(F) is yaw-independent and F sits at the canvas
    // center. At visualYaw == 0 it returns pivotCameraIso. The DETACHED
    // entity-canvas composite must place entities with getEffectiveCameraIso()
    // (not the raw camera pos) so detached and GRID pivot together; the full
    // contract is in docs/design/camera-yaw-pivot.md.
    const vec3 cameraFocusWorld = getRenderManager().getDefaultRotationPivotFocus();
    return IRMath::cameraYawPivotOffset(pivotCameraIso, cameraFocusWorld, visualYaw);
}
float getCameraPanYaw() {
    if (isSpatialViewEnabled())
        return 0.0f;
    return cameraPanYawForPivot(
        getRenderManager().getRotationPivotMode(),
        getRenderManager().hasRotationPivotFocus(),
        IRPrefab::Camera::getYaw()
    );
}
vec2 getCameraZoom() {
    return getRenderManager().getCameraZoom();
}
vec2 getTriangleStepSizeScreen() {
    return getRenderManager().getTriangleStepSizeScreen();
}
ivec2 getViewport() {
    return getRenderManager().getViewport();
}
ivec2 getOutputScaleFactor() {
    return getRenderManager().getOutputScaleFactor();
}
bool readDefaultFramebuffer(int x, int y, int width, int height, void *rgbaData) {
    return device()->readDefaultFramebuffer(x, y, width, height, rgbaData);
}
CompositeDepthSample readbackCompositeDepth(ivec2 px) {
    CompositeDepthSample sample;
    sample.pixel_ = px;

    const auto framebufferOpt = IREntity::getComponentOptional<C_TrixelCanvasFramebuffer>(
        getRenderManager().getMainFramebuffer()
    );
    if (!framebufferOpt.has_value()) {
        return sample;
    }
    const auto &framebuffer = *framebufferOpt.value();
    const ivec2 resolution = framebuffer.getResolutionPlusBuffer();
    if (px.x < 0 || px.y < 0 || px.x >= resolution.x || px.y >= resolution.y) {
        return sample;
    }

    const int texelY = compositeDepthTextureRow(px.y, resolution.y);

    // Flush so the readback sees this frame's committed composite. On Metal this
    // is the mandatory commit-and-wait before getBytes; OpenGL uses glFinish.
    device()->finish();

    // gl_FragDepth is written directly as window depth in [0, 1] on both
    // backends (the shader stores `normalizeDistance(...)`), so the value read
    // back IS the normalized distance — no NDC depth-range conversion needed.
    float windowDepth = 1.0f;
    framebuffer.getTextureDepth().getSubImage2D(
        px.x,
        texelY,
        1,
        1,
        PixelDataFormat::DEPTH_COMPONENT,
        PixelDataType::FLOAT32,
        &windowDepth
    );

    sample.normDepth_ = windowDepth;
    sample.rawDist_ = compositeRawDepthFromNormalized(windowDepth);
    sample.valid_ = true;
    return sample;
}
ivec2 getMainFramebufferCenterPixel() {
    const auto framebufferOpt = IREntity::getComponentOptional<C_TrixelCanvasFramebuffer>(
        getRenderManager().getMainFramebuffer()
    );
    if (!framebufferOpt.has_value()) {
        return ivec2(-1, -1);
    }
    return framebufferCenterPixel((*framebufferOpt.value()).getResolutionPlusBuffer());
}
vec2 windowPointsToFramebufferPx(vec2 windowPoints) {
    return getRenderManager().windowPointsToFramebufferPx(windowPoints);
}
vec2 framebufferPxToWindowPoints(vec2 framebufferPx) {
    return getRenderManager().framebufferPxToWindowPoints(framebufferPx);
}

namespace {

// Viewport pixel of the output view's origin: the corner of the quad
// FRAMEBUFFER_TO_SCREEN draws. The letterbox offset is measured to the output
// resolution, and the quad extends half the scaled extra pixel buffer past it
// on every side.
vec2 outputViewOriginFramebufferPx() {
    const vec2 bufferCorrection = vec2(IRConstants::kSizeExtraPixelBuffer) / vec2(2.0f) *
                                  vec2(getRenderManager().getOutputScaleFactor());
    return getRenderManager().screenToOutputWindowOffset() - bufferCorrection;
}

// Cursor position, in window points, that getMousePositionOutputView() reads
// back as @p outputViewPx.
vec2 outputViewPxToWindowPoints(vec2 outputViewPx) {
    return framebufferPxToWindowPoints(outputViewPx + outputViewOriginFramebufferPx());
}

} // namespace

namespace {

vec2 windowPointsToOutputViewPx(vec2 windowPoint) {
    return windowPointsToFramebufferPx(windowPoint) - outputViewOriginFramebufferPx();
}

} // namespace

vec2 getMousePositionOutputView() {
    return windowPointsToOutputViewPx(IRInput::getMousePosition());
}
vec2 getMousePositionMainFramebuffer() {
    return getMousePositionOutputView() / vec2(getRenderManager().getOutputScaleFactor());
}
namespace {

// Output-framebuffer pixel, top-down, where the centre of the main framebuffer
// is drawn: the screen half of FRAMEBUFFER_TO_SCREEN's placement, camera
// residual included.
vec2 mainFramebufferCenterOutputPx() {
    const auto entity = getRenderManager().getMainFramebuffer();
    const auto &transform = IREntity::getComponent<C_WorldTransform>(entity);
    const vec2 offset = IRMath::isoDeltaToScreenDelta(
                            IRMath::pos3DtoPos2DIso(transform.translation_),
                            getTriangleStepSizeScreen()
                        ) +
                        vec2(
                            IRPrefab::Camera::screenResidual(
                                getEffectiveCameraIso(),
                                getCameraZoom(),
                                getOutputScaleFactor()
                            )
                        );
    return vec2(getViewport()) * 0.5f + vec2(offset.x, -offset.y);
}

vec2 mainFramebufferHalfResolution() {
    const auto &framebuffer =
        IREntity::getComponent<C_TrixelCanvasFramebuffer>(getRenderManager().getMainFramebuffer());
    return vec2(framebuffer.getResolutionPlusBuffer()) * 0.5f;
}

} // namespace

ivec2 mouseMainFramebufferPixel() {
    const vec2 pixel = (windowPointsToFramebufferPx(IRInput::getMousePosition()) -
                        mainFramebufferCenterOutputPx()) /
                           vec2(getOutputScaleFactor()) +
                       mainFramebufferHalfResolution();
    return ivec2(IRMath::floor(pixel));
}

vec2 mainFramebufferPixelToWindowPoints(vec2 framebufferPixel) {
    return framebufferPxToWindowPoints(
        (framebufferPixel - mainFramebufferHalfResolution()) * vec2(getOutputScaleFactor()) +
        mainFramebufferCenterOutputPx()
    );
}

ivec2 guiTrixelToScreenPx(vec2 guiTrixel) {
    const EntityId guiCanvas = getCanvas("gui");
    if (guiCanvas == IREntity::kNullEntity) {
        return ivec2(0);
    }
    const vec2 guiSize =
        vec2(IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(guiCanvas).size_);
    if (guiSize.x <= 0.0f || guiSize.y <= 0.0f) {
        return ivec2(0);
    }
    const vec2 fbRes = vec2(
        IREntity::getComponent<IRComponents::C_TrixelCanvasFramebuffer>("mainFramebuffer")
            .getResolutionPlusBuffer()
    );

    // Forward chain (System<HITBOX_MOUSE_TEST_GUI>::beginTick):
    //   guiTrixel = getMousePositionMainFramebuffer() / fbRes * guiSize
    // so the main-framebuffer pixel is guiTrixel / guiSize * fbRes, and the
    // cursor position is that run back through getMousePositionMainFramebuffer.
    const vec2 outputViewPx =
        guiTrixel / guiSize * fbRes * vec2(getRenderManager().getOutputScaleFactor());
    const vec2 screenPx = outputViewPxToWindowPoints(outputViewPx);
    return ivec2(IRMath::round(screenPx.x), IRMath::round(screenPx.y));
}
vec2 windowPointsToGuiTrixel(vec2 windowPoint) {
    const auto guiCanvas = getCanvas("gui");
    if (guiCanvas == IREntity::kNullEntity)
        return vec2(0);
    const vec2 guiSize(IREntity::getComponent<C_TriangleCanvasTextures>(guiCanvas).size_);
    const vec2 fbRes(
        IREntity::getComponent<C_TrixelCanvasFramebuffer>("mainFramebuffer")
            .getResolutionPlusBuffer()
    );
    const vec2 outputView =
        windowPointsToFramebufferPx(windowPoint) - outputViewOriginFramebufferPx();
    return outputView / vec2(getOutputScaleFactor()) / fbRes * guiSize;
}
vec2 getGameResolution() {
    return getRenderManager().getGameResolution();
}

vec2 getMainCanvasSizeTrixels() {
    return getRenderManager().getMainCanvasSizeTriangles();
}

namespace {

vec2 windowPointCanvasIso(vec2 windowPoint) {
    return IRMath::pos2DScreenToPos2DIso(
               windowPointsToOutputViewPx(windowPoint),
               IRRender::getTriangleStepSizeScreen()
           ) -
           getMainCanvasSizeTrixels() / getCameraZoom() / vec2(2.0f);
}

} // namespace

vec2 mousePosition2DIsoScreenRender() {
    return windowPointCanvasIso(IRInput::getMousePosition());
}

vec2 mousePosition2DIsoWorldRender() {
    return mousePosition2DIsoScreenRender() - IRRender::getEffectiveCameraIso();
}

namespace {

// Where the main canvas displays a point, relative to that point's own iso
// projection. A voxel face cell rasterizes as two texels stacked in iso Y, and
// the gather shows each texel as a rectangle, so the drawn footprint of a cell
// sits half a texel below its geometric projection. The texel is one
// subdivided iso unit, hence the divide.
vec2 displayedIsoBias() {
    if (isSpatialViewEnabled())
        return vec2(0.0f);
    // Continuous-yaw scatter emits geometric face quads, not gathered rectangles.
    if (IRPrefab::Camera::getYawSplit().second != 0.0f)
        return vec2(0.0f);
    return vec2(0.0f, 0.5f / static_cast<float>(getVoxelRenderEffectiveSubdivisions()));
}

// Window pixel whose cursor reads @p canvasIso from windowPointCanvasIso() minus the
// camera offset: that chain run in reverse on the same live terms.
vec2 canvasIsoToMouseWindowPoints(vec2 canvasIso) {
    const vec2 isoScreen = canvasIso + IRRender::getEffectiveCameraIso() +
                           getMainCanvasSizeTrixels() / getCameraZoom() / vec2(2.0f);
    const vec2 outputView = isoScreen * IRRender::getTriangleStepSizeScreen();
    return outputViewPxToWindowPoints(outputView);
}

ivec2 canvasIsoToMouseScreenPx(vec2 canvasIso) {
    return IRMath::roundVec(canvasIsoToMouseWindowPoints(canvasIso));
}

IRMath::CardinalIndex rasterCardinalIndex() {
    return IRMath::rasterYawCardinalIndex(IRPrefab::Camera::getRasterYaw());
}

} // namespace

float canvasIsoDepthOfWorldPos(vec3 worldPos) {
    if (isSpatialViewEnabled())
        return viewDepth(worldPos);
    const vec3 rotated = IRMath::rotateCardinalZ(worldPos, rasterCardinalIndex());
    return IRMath::pos3DtoDistance(rotated);
}

vec3 mouseWorldPos3DAtIsoDepth(float canvasIsoDepth) {
    return windowPointWorldPos3DAtIsoDepth(IRInput::getMousePosition(), canvasIsoDepth);
}

vec3 windowPointWorldPos3DAtIsoDepth(vec2 windowPoint, float canvasIsoDepth) {
    if (isSpatialViewEnabled())
        return windowPointsToDisplayedWorldPos3DAtViewDepth(windowPoint, canvasIsoDepth);
    // Screen-to-world picking uses the raster-yaw inverse only:
    //   world = R_z(-rasterYaw) · isoPixelToPos3D · screen
    // isoPixelToPos3D recovers the unique 3D point at the requested depth
    // (= rotated.x + rotated.y + rotated.z under rasterYaw);
    // rotateCardinalZInv lifts it back to the world frame.
    const vec2 canvasIso = windowPointCanvasIso(windowPoint) - IRRender::getEffectiveCameraIso();
    const vec3 rotatedWorld = IRMath::isoPixelToPos3D(
        static_cast<int>(IRMath::floor(canvasIso.x)),
        static_cast<int>(IRMath::floor(canvasIso.y)),
        canvasIsoDepth
    );
    return IRMath::rotateCardinalZInv(rotatedWorld, rasterCardinalIndex());
}

namespace {

// World point at @p canvasIsoDepth behind what the main canvas displays at
// camera-relative canvas iso position @p displayedIso.
vec3 displayedIsoToWorldPos3D(vec2 displayedIso, float canvasIsoDepth) {
    if (isSpatialViewEnabled())
        return unprojectView(displayedIso, canvasIsoDepth);
    const auto cardinal = rasterCardinalIndex();
    if (IRPrefab::Camera::getYawSplit().second == 0.0f) {
        return IRMath::rotateCardinalZInv(
            IRMath::isoPixelToPos3D(displayedIso - displayedIsoBias(), canvasIsoDepth),
            cardinal
        );
    }
    const float yaw = IRPrefab::Camera::getYaw();
    const vec3 origin = IRMath::isoPixelToPos3DYawed(displayedIso, 0.0f, yaw);
    const vec3 direction = IRMath::isoPixelToPos3DYawed(vec2(0.0f), 3.0f, yaw);
    const vec3 cardinalOrigin = IRMath::rotateCardinalZ(origin, cardinal);
    const vec3 cardinalDirection = IRMath::rotateCardinalZ(direction, cardinal);
    // Keep the public depth-plane convention shared by cardinal snapshot bounds
    // and drag anchors while following the continuously projected screen ray.
    const float originDepth = cardinalOrigin.x + cardinalOrigin.y + cardinalOrigin.z;
    const float depthStep = cardinalDirection.x + cardinalDirection.y + cardinalDirection.z;
    return origin + direction * ((canvasIsoDepth - originDepth) / depthStep);
}

} // namespace

vec3 mouseWorldPos3DAtIsoDepthExact(float canvasIsoDepth) {
    if (isSpatialViewEnabled())
        return windowPointsToDisplayedWorldPos3DAtViewDepth(
            IRInput::getMousePosition(),
            canvasIsoDepth
        );
    return displayedIsoToWorldPos3D(
        windowPointCanvasIso(IRInput::getMousePosition()) - IRRender::getEffectiveCameraIso(),
        canvasIsoDepth
    );
}

vec3 mainCanvasTexelWorldPos3DAtIsoDepth(ivec2 texel, float canvasIsoDepth) {
    // Raw main-canvas texels belong to the cardinal storage frame, even when
    // continuous-yaw geometry is presented by the separate per-axis scatter.
    const float subdivisions = static_cast<float>(getVoxelRenderEffectiveSubdivisions());
    const vec2 iso =
        (vec2(texel) -
         vec2(IREntity::getComponent<C_TriangleCanvasTextures>(getCanvas("main")).size_) / 2.0f +
         vec2(0.5f)) /
            subdivisions -
        IRRender::getEffectiveCameraIso() - vec2(0.0f, 0.5f / subdivisions);
    return IRMath::rotateCardinalZInv(
        IRMath::isoPixelToPos3D(iso, canvasIsoDepth),
        rasterCardinalIndex()
    );
}

ivec2 worldPos3DToMouseScreenPx(vec3 worldPos) {
    if (isSpatialViewEnabled())
        return canvasIsoToMouseScreenPx(projectWorldToView(worldPos));
    const float yaw = IRPrefab::Camera::getYaw();
    if (IRPrefab::Camera::computeYawSplit(yaw).second != 0.0f) {
        return canvasIsoToMouseScreenPx(IRMath::pos3DtoPos2DIsoYawed(worldPos, yaw));
    }
    // +0.5 aims the iso cell centre, so mouseWorldPos3DAtIsoDepth's floor
    // lands on worldPos's own iso pixel.
    const vec3 rotated = IRMath::rotateCardinalZ(worldPos, rasterCardinalIndex());
    return canvasIsoToMouseScreenPx(IRMath::pos3DtoPos2DIso(rotated) + vec2(0.5f));
}

vec2 worldPos3DToWindowPointsExact(vec3 worldPos) {
    if (isSpatialViewEnabled())
        return canvasIsoToMouseWindowPoints(projectWorldToView(worldPos));
    const vec2 iso =
        IRPrefab::Camera::getYawSplit().second == 0.0f
            ? IRMath::pos3DtoPos2DIso(IRMath::rotateCardinalZ(worldPos, rasterCardinalIndex()))
            : IRMath::pos3DtoPos2DIsoYawed(worldPos, IRPrefab::Camera::getYaw());
    return canvasIsoToMouseWindowPoints(iso + displayedIsoBias());
}

vec3 windowPointsToWorldPos3DAtViewDepth(vec2 windowPoint, float depth) {
    const vec2 outputView =
        windowPointsToFramebufferPx(windowPoint) - outputViewOriginFramebufferPx();
    const vec2 iso = outputView / getTriangleStepSizeScreen() -
                     getMainCanvasSizeTrixels() / getCameraZoom() / vec2(2.0f) -
                     getEffectiveCameraIso() - displayedIsoBias();
    return unprojectView(iso, depth);
}

vec2 cameraRasterCorrectionFramebufferPx() {
    const auto cameraIso = getEffectiveCameraIso();
    const auto zoom = getCameraZoom();
    return IRPrefab::Camera::rasterCorrectionFramebufferPx(
        cameraIso,
        zoom,
        getOutputScaleFactor(),
        IRPrefab::Camera::zoomFrame(cameraIso, zoom)
    );
}

vec3 windowPointsToDisplayedWorldPos3DAtViewDepth(vec2 windowPoint, float depth) {
    const auto geometricPoint = framebufferPxToWindowPoints(
        windowPointsToFramebufferPx(windowPoint) - cameraRasterCorrectionFramebufferPx()
    );
    return windowPointsToWorldPos3DAtViewDepth(geometricPoint, depth);
}

ivec2 worldPos3DToMouseScreenPxExact(vec3 worldPos) {
    return IRMath::roundVec(worldPos3DToWindowPointsExact(worldPos));
}

namespace {

vec2 mouseCanvasIsoScaled() {
    const int subdivisions = getVoxelRenderEffectiveSubdivisions();
    return IRRender::mousePosition2DIsoWorldRender() * static_cast<float>(subdivisions);
}

} // namespace

ivec2 mouseTrixelPositionWorld() {
    const ivec2 canvasSize = getRenderManager().getMainCanvasSizeTriangles();
    const ivec2 z1 = IRMath::trixelOriginOffsetZ1(canvasSize);
    const int shaderMod = (z1.x + z1.y) & 1;

    const vec2 triIndex = IRMath::pos2DIsoToTriangleIndex(mouseCanvasIsoScaled(), shaderMod);
    // Use floor() not truncation: truncation gives 0 for -0.5..0, breaking negative x coords
    return ivec2(IRMath::floor(triIndex + vec2(1, 1)));
}

ivec2 mouseCanvasTexelWorld() {
    const auto main = getCanvas("main");
    const auto behavior = IREntity::getComponentOptional<C_TrixelCanvasRenderBehavior>(main);
    const auto settings = behavior ? **behavior : C_TrixelCanvasRenderBehavior{};
    const vec2 camera = settings.useCameraPositionIso_ ? getEffectiveCameraIso() : vec2(0);
    const auto localZoom = IREntity::getComponentOptional<C_ZoomLevel>(main);
    const vec2 zoom =
        settings.useCameraZoom_ ? getCameraZoom() : (localZoom ? (*localZoom)->zoom_ : vec2(1));
    const vec2 size(IREntity::getComponent<C_TriangleCanvasTextures>(main).size_);
    const vec2 target = mainFramebufferHalfResolution() * 2.0f;
    const auto gather = canvasGather(
        settings,
        IRPrefab::Camera::zoomFrame(camera, zoom),
        camera,
        zoom,
        getVoxelRenderEffectiveSubdivisions(),
        target,
        size,
        getMainCanvasSizeTrixels()
    );
    const vec2 fragment = gatherFragmentCenter(mouseMainFramebufferPixel(), target.y);
    const vec2 scale = size / gather.extent_;
    const vec2 raw =
        IRMath::floor((fragment - gather.center_) * vec2(scale.x, -scale.y) + size * 0.5f);
    return ivec2(raw) - IRMath::trixelOriginOffsetZ1(ivec2(size)) -
           ivec2(IRMath::floor(gather.cameraOffset_));
}

MouseTrixelPick getMouseTrixelPick() {
    if (IRRender::getNamedResourceOrNull<Buffer>("HoveredEntityIdBuffer") == nullptr) {
        return {};
    }
    return getRenderManager().mouseTrixelPick();
}

std::uint64_t newestCompletedMouseTrixelPickFrameId() {
    return getRenderManager().newestCompletedMouseTrixelPickFrameId();
}

void publishMouseTrixelPick(Buffer *hoverBuffer) {
    getRenderManager().publishMouseTrixelPick(hoverBuffer);
}

IREntity::EntityId getEntityIdAtMouseTrixel() {
    return getMouseTrixelPick().entity_;
}

void setCameraZoom(float zoom) {
    getRenderManager().setCameraZoom(zoom);
}

void setCameraPosition2DIso(vec2 pos) {
    getRenderManager().setCameraPosition2DIso(pos);
}

void panCamera(vec2 deltaIso) {
    getRenderManager().panCamera(deltaIso);
}

void setCameraVisualYaw(float degrees) {
    IRPrefab::Camera::setYaw(IRMath::radians(degrees));
}

void setSubdivisionMode(SubdivisionMode mode) {
    getRenderManager().setSubdivisionMode(mode);
}

SubdivisionMode getSubdivisionMode() {
    return getRenderManager().getSubdivisionMode();
}

void setRotationPivotMode(RotationPivotMode mode) {
    getRenderManager().setRotationPivotMode(mode);
}

RotationPivotMode getRotationPivotMode() {
    return getRenderManager().getRotationPivotMode();
}

void setRotationPivotFocus(vec3 focusWorld) {
    getRenderManager().setRotationPivotFocus(focusWorld);
}

void clearRotationPivotFocus() {
    getRenderManager().clearRotationPivotFocus();
}

void reseedSpatialDefaultRotationPivotFocus() {
    getRenderManager().reseedSpatialDefaultRotationPivotFocus();
}

bool hasRotationPivotFocus() {
    return getRenderManager().hasRotationPivotFocus();
}

vec3 getRotationPivotFocus() {
    return getRenderManager().getRotationPivotFocus();
}

vec3 getDefaultRotationPivotFocus() {
    return getRenderManager().getDefaultRotationPivotFocus();
}

float getViewReferenceHeight() {
    return getRenderManager().getViewReferenceHeight();
}

void setVoxelRenderSubdivisions(int subdivisions) {
    getRenderManager().setVoxelRenderSubdivisions(subdivisions);
}

int getVoxelRenderSubdivisions() {
    return getRenderManager().getVoxelRenderSubdivisions();
}

int getVoxelRenderEffectiveSubdivisions() {
    return getRenderManager().getVoxelRenderEffectiveSubdivisions();
}

int getVoxelRenderEffectiveSubdivisionsForZoom(vec2 zoom) {
    return getRenderManager().getVoxelRenderEffectiveSubdivisionsForZoom(zoom);
}

void zoomMainBackgroundPatternIn() {
    getRenderManager().zoomMainBackgroundPatternIn();
}

void zoomMainBackgroundPatternOut() {
    getRenderManager().zoomMainBackgroundPatternOut();
}

void setGuiScale(int scale) {
    getRenderManager().setGuiScale(scale);
}

int getGuiScale() {
    return getRenderManager().getGuiScale();
}

void setGuiCanvasFullResolution() {
    getRenderManager().setGuiCanvasFullResolution();
}

void setHoveredTrixelVisible(bool visible) {
    getRenderManager().setHoveredTrixelVisible(visible);
}

bool isHoveredTrixelVisible() {
    return getRenderManager().isHoveredTrixelVisible();
}

void setSunDirection(vec3 dir) {
    IR_ASSERT(
        dir.z <= 0.0f,
        "Sun direction points from the world toward the sun; +Z is down, so z must be <= 0"
    );
    getRenderManager().settings().sunDirection_ = normalizedSunDirection(dir);
}

vec3 getSunDirection() {
    return getRenderManager().settings().sunDirection_;
}

void setSunIntensity(float intensity) {
    getRenderManager().settings().sunIntensity_ = IRMath::max(0.0f, intensity);
}

float getSunIntensity() {
    return getRenderManager().settings().sunIntensity_;
}

void setSunAmbient(float ambient) {
    getRenderManager().settings().sunAmbient_ = IRMath::clamp(ambient, 0.0f, 1.0f);
}

float getSunAmbient() {
    return getRenderManager().settings().sunAmbient_;
}

void setSunShadowsEnabled(bool enabled) {
    getRenderManager().settings().sunShadowsEnabled_ = enabled;
}

bool getSunShadowsEnabled() {
    return getRenderManager().settings().sunShadowsEnabled_;
}

void setVoxelOcclusionCullEnabled(bool enabled) {
    getRenderManager().settings().voxelOcclusionCullEnabled_ = enabled;
}

bool getVoxelOcclusionCullEnabled() {
    return getRenderManager().settings().voxelOcclusionCullEnabled_;
}

void setVoxelPerVoxelOcclusionEnabled(bool enabled) {
    getRenderManager().settings().voxelPerVoxelOcclusionEnabled_ = enabled;
}

bool getVoxelPerVoxelOcclusionEnabled() {
    return getRenderManager().settings().voxelPerVoxelOcclusionEnabled_;
}

void setAOEnabled(bool enabled) {
    getRenderManager().settings().aoEnabled_ = enabled;
}

bool getAOEnabled() {
    return getRenderManager().settings().aoEnabled_;
}

void setDebugOverlay(DebugOverlayMode mode) {
    getRenderManager().settings().debugOverlayMode_ = mode;
}

DebugOverlayMode getDebugOverlay() {
    return getRenderManager().settings().debugOverlayMode_;
}

void setDepthColorDebug(bool on, float extent) {
    RenderSettings &settings = getRenderManager().settings();
    settings.depthColorDebugOn_ = on;
    settings.depthColorDebugExtent_ = extent;
}

bool getDepthColorDebugMode() {
    return getRenderManager().settings().depthColorDebugOn_;
}

float getDepthColorDebugExtent() {
    return getRenderManager().settings().depthColorDebugExtent_;
}

void setHDREnabled(bool enabled) {
    getRenderManager().settings().hdrEnabled_ = enabled;
}

bool getHDREnabled() {
    return getRenderManager().settings().hdrEnabled_;
}

void setExposure(float exposure) {
    getRenderManager().settings().hdrExposure_ = IRMath::max(0.0f, exposure);
}

float getExposure() {
    return getRenderManager().settings().hdrExposure_;
}

void setSkyIntensity(float intensity) {
    getRenderManager().settings().skyIntensity_ = IRMath::max(0.0f, intensity);
}

float getSkyIntensity() {
    return getRenderManager().settings().skyIntensity_;
}

void setSkyColor(vec3 color) {
    getRenderManager().settings().skyColor_ = color;
}

vec3 getSkyColor() {
    return getRenderManager().settings().skyColor_;
}

namespace {
// Resolve the engine-default "gui" trixel canvas, or nullptr when none exists
// (headless / pre-render contexts). Shared by the GUI shape-draw entry points
// so the canvas lookup lives in one place.
IRComponents::C_TriangleCanvasTextures *guiCanvasTexturesOrNull() {
    const IREntity::EntityId guiCanvas = getCanvas("gui");
    if (guiCanvas == IREntity::kNullEntity) {
        return nullptr;
    }
    return &IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(guiCanvas);
}
} // namespace

void drawGuiDisc(ivec2 center, int radius, Color color) {
    IRComponents::C_TriangleCanvasTextures *canvas = guiCanvasTexturesOrNull();
    if (canvas == nullptr) {
        return;
    }
    // Reused across calls so the per-scanline span buffers amortize; the render
    // path is single-threaded, so a function-local scratch is safe.
    static RectFillScratch scratch;
    fillDisc(*canvas, center, radius, color, kGuiTextDistance, scratch);
}

void drawGuiLine(ivec2 from, ivec2 to, Color color) {
    IRComponents::C_TriangleCanvasTextures *canvas = guiCanvasTexturesOrNull();
    if (canvas == nullptr) {
        return;
    }
    drawLine(*canvas, from, to, color, kGuiTextDistance);
}

void fillGuiRect(ivec2 pos, ivec2 size, Color color) {
    IRComponents::C_TriangleCanvasTextures *canvas = guiCanvasTexturesOrNull();
    if (canvas == nullptr || size.x <= 0 || size.y <= 0) {
        return;
    }
    static RectFillScratch scratch;
    fillRect(*canvas, pos, size, color, kGuiTextDistance, scratch);
}

} // namespace IRRender
