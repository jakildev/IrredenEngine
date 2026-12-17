#ifndef RENDER_MANAGER_H
#define RENDER_MANAGER_H

// #include <irreden/ir_input.hpp>
#include <irreden/ir_entity.hpp>

#include <irreden/render/ir_render_types.hpp>
#include <irreden/render/buffer.hpp>
#include <irreden/render/default_pivot_latch.hpp>
#include <irreden/render/gpu_readback_ring.hpp>
#include <irreden/render/presented_pick.hpp>
#include <irreden/render/renderer_impl.hpp>
#include <irreden/render/spatial_pivot_state.hpp>
#include <irreden/render/voxel_pool_allocation.hpp>

#include <irreden/voxel/components/component_voxel.hpp>

#include <array>
#include <chrono>
#include <functional>
#include <string>

using namespace IRComponents;
using namespace IREntity;

namespace IRRender {

class RenderManager {
  public:
    RenderManager(ivec2 gameResolution, FitMode fitMode = FitMode::FIT);
    ~RenderManager();

    // Physical framebuffer extent of the screen target, in pixels.
    inline ivec2 getViewport() const {
        return m_viewport;
    }
    // Cursor-space conversions between logical window points (GLFW cursor
    // units) and the physical framebuffer pixels getViewport() is in. Both use
    // the extents beginFrame cached, so a forward and an inverse mapping taken
    // in one frame share one ratio. A zero-sized window or framebuffer
    // (minimized, or before the first frame) maps everything to (0, 0).
    vec2 windowPointsToFramebufferPx(vec2 windowPoints) const;
    vec2 framebufferPxToWindowPoints(vec2 framebufferPx) const;
    inline ivec2 getGameResolution() const {
        return m_gameResolution;
    }
    inline ivec2 getOutputResolution() const {
        return m_outputResolution;
    }
    inline ivec2 getOutputScaleFactor() const {
        return m_outputScaleFactor;
    }

    EntityId getCanvas(std::string canvasName);
    inline EntityId getMainFramebuffer() const {
        return m_mainFramebuffer;
    }
    vec2 getCameraPosition2DIso() const;
    vec2 getCameraZoom() const;
    vec2 getTriangleStepSizeScreen() const;
    vec2 getTriangleStepSizeGameResolution() const;
    ivec2 getMainCanvasSizeTriangles() const;
    vec2 screenToOutputWindowOffset() const;
    void setSubdivisionMode(SubdivisionMode mode);
    SubdivisionMode getSubdivisionMode() const;
    void setRotationPivotMode(RotationPivotMode mode);
    RotationPivotMode getRotationPivotMode() const;
    // Explicit world-space point of interest to rotate the camera Z-yaw about
    // in CAMERA_CENTER mode. Content there rotates in place instead of arcing
    // about the z=0 world point under screen center. When unset, the pivot falls
    // back to that screen-center point. The choice of
    // focus (cursor / selection / scene centroid) is a creation-level policy;
    // the engine only consumes the point.
    void setRotationPivotFocus(vec3 focusWorld);
    void clearRotationPivotFocus();
    void reseedSpatialDefaultRotationPivotFocus();
    bool hasRotationPivotFocus() const;
    vec3 getRotationPivotFocus() const;
    // Focus the DEFAULT (no explicit override) CAMERA_CENTER pivot rotates
    // about: the surface that was under the viewport center when the last
    // rotation gesture started, acquired by @ref
    // updateDefaultRotationPivotFocus and held until the next one. The point is
    // derived live from the current camera position on every call, so a pan
    // carries it along; only its iso DEPTH and the view offset are latched.
    // Depth 0 with no offset — before the first acquisition — is the fallback.
    vec3 getDefaultRotationPivotFocus() const;
    vec2 getSpatialEffectiveCameraIso() const;
    // Iso offset every CAMERA_CENTER branch of getEffectiveCameraIso adds to
    // the raw camera: what keeps the view still when a gesture at non-zero yaw
    // re-anchors onto a different point of the crosshair ray. Zero until such
    // an acquisition.
    vec2 getDefaultPivotViewOffsetIso() const;
    // World z of the content the camera is looking at, as far as the pivot
    // knows it: the explicit focus's height, the height of the surface the
    // default pivot last acquired, or 0 in ORIGIN mode.
    float getViewReferenceHeight() const;
    // Stamp the pose the main composite is drawing this frame with — the
    // source a gesture starting next frame acquires from. Called once per
    // frame by TRIXEL_TO_FRAMEBUFFER.
    void stampDefaultPivotSourceFrame();
    // Iso coordinate of the main canvas center with no camera applied.
    vec2 getCanvasCenterIso() const;
    // Iso coordinate of the viewport center — the point a world position must
    // project to (before the camera offset) to land at screen center.
    vec2 getViewCenterIso() const;
    void setVoxelRenderSubdivisions(int subdivisions);
    int getVoxelRenderSubdivisions() const;
    int getVoxelRenderEffectiveSubdivisions() const;
    int getVoxelRenderEffectiveSubdivisionsForZoom(vec2 zoom) const;
    void setCameraZoom(float zoom);
    void setCameraPosition2DIso(vec2 pos);
    void zoomMainBackgroundPatternIn();
    void zoomMainBackgroundPatternOut();

    void setGuiScale(int scale);
    int getGuiScale() const;
    // Opt-in (default off): resize the GUI canvas to the native framebuffer
    // pixel resolution (1 GUI trixel == 1 framebuffer pixel) so GUI text /
    // widgets render small and crisp instead of at the coarse iso-canvas
    // resolution. A creation that enables this owns laying its GUI out for
    // the finer coordinate space. Overrides guiScale-based sizing.
    void setGuiCanvasFullResolution();

    void setHoveredTrixelVisible(bool visible);
    bool isHoveredTrixelVisible() const;

    void setPresentedPickPreviousCompletedFault(bool enabled);
    void publishMouseTrixelPick(Buffer *hoverBuffer);
    void setMouseTrixelPickQuery(std::function<void(ivec2, Buffer *)> query);
    // Requests for the same frame/pixel share one submission and each consumer
    // takes or cancels its own subscription independently.
    bool requestMouseTrixelPickQuery(
        std::uint64_t frameId, ivec2 cursorPixel, PickConsumer consumer = PickConsumer::ENTITY_HOVER
    );
    void cancelMouseTrixelPickQuery(
        std::uint64_t frameId, ivec2 cursorPixel, PickConsumer consumer = PickConsumer::ENTITY_HOVER
    );
    void prepareMouseTrixelPickQuery();
    bool takeMouseTrixelPickQuery(
        std::uint64_t frameId,
        ivec2 cursorPixel,
        MouseTrixelPick &result,
        double &delayMs,
        PickConsumer consumer = PickConsumer::ENTITY_HOVER
    );
    MouseTrixelPick mouseTrixelPick();
    std::uint64_t newestCompletedMouseTrixelPickFrameId();
    void resetMouseTrixelPickStats(bool enabled);
    void recordPickInputPoll(double seconds);
    const std::vector<float> &pickAgeAtDispatchMs() const;
    std::uint64_t staleMouseTrixelPickInputTicks() const;

    void setSunDirection(vec3 dir);
    vec3 getSunDirection() const;
    void setSunIntensity(float intensity);
    float getSunIntensity() const;
    void setSunAmbient(float ambient);
    float getSunAmbient() const;
    void setSunShadowsEnabled(bool enabled);
    bool getSunShadowsEnabled() const;
    void setAOEnabled(bool enabled);
    bool getAOEnabled() const;
    void setVoxelOcclusionCullEnabled(bool enabled);
    bool getVoxelOcclusionCullEnabled() const;
    void setVoxelPerVoxelOcclusionEnabled(bool enabled);
    bool getVoxelPerVoxelOcclusionEnabled() const;

    void setDebugOverlay(DebugOverlayMode mode);
    DebugOverlayMode getDebugOverlay() const;

    void setDepthColorDebug(bool on, float extent);
    bool getDepthColorDebugMode() const;
    float getDepthColorDebugExtent() const;

    void setHDREnabled(bool enabled);
    bool getHDREnabled() const;
    void setExposure(float exposure);
    float getExposure() const;
    void setSkyIntensity(float intensity);
    float getSkyIntensity() const;
    void setSkyColor(vec3 color);
    vec3 getSkyColor() const;

    void beginFrame();
    // A higher layer decides whether framebuffer targets follow the window
    // and owns any prefab resources that must follow the same resize.
    void beginFrame(bool followViewport, void (*onFramebufferResize)(ivec2));
    void renderFrame();
    void presentFrame();
    // Acquire the depth-aware default pivot focus if this frame starts a
    // rotation gesture. Called once from @ref beginFrame, ahead of the RENDER
    // pipeline, so every stage in a frame reads ONE focus value. The WHEN is
    // DefaultPivotLatch's (default_pivot_latch.hpp); this function owns only
    // the readback the latch admits.
    void updateDefaultRotationPivotFocus();
    void printRenderInfo();

    VoxelPoolAllocation allocateVoxels(unsigned int size, std::string canvasName = "main");

    void deallocateVoxels(size_t startIndex, size_t size, std::string canvasName = "main");

    void markVoxelPoolRangeActive(size_t startIndex, size_t count, std::string canvasName = "main");
    void
    markVoxelPoolRangeInactive(size_t startIndex, size_t count, std::string canvasName = "main");
    void markVoxelPoolVoxelActive(size_t voxelIndex, bool active, std::string canvasName = "main");
    void resyncVoxelPoolRangeFromColors(
        size_t startIndex, size_t count, std::string canvasName = "main"
    );

    EntityId createCanvas(
        std::string name, ivec3 voxelPoolSize, ivec2 trixelSize, EntityId framebuffer = EntityId{}
    );

    bool hasCanvas(const std::string &name) const;

    /// Register a canvas entity created outside `createCanvas` (a trixel
    /// canvas prefab) under @p name for `getCanvas`. @p name must be free.
    void registerCanvas(const std::string &name, EntityId canvas);

    void setActiveCanvas(const std::string &name);
    EntityId getActiveCanvasEntity() const;

  private:
    std::unique_ptr<RenderImpl> m_renderImpl;
    // tmp
    GlobalConstantsGLSL m_globalConstantsGLSL;
    Buffer m_bufferUniformConstantsGLSL;
    // Buffer m_bufferVoxelPositions;
    // Buffer m_bufferVoxelColors;
    EntityId m_mainFramebuffer;
    EntityId m_mainCanvas;
    EntityId m_backgroundCanvas;
    int m_guiScale = 1;
    bool m_guiFullResolution = false;
    EntityId m_guiCanvas;
    // EntityId m_playerCanvas;
    EntityId m_camera;
    ivec2 m_viewport;
    ivec2 m_windowExtentPoints;
    ivec2 m_gameResolution;
    ivec2 m_outputResolution;
    ivec2 m_outputScaleFactor;
    std::unordered_map<std::string, EntityId> m_canvasMap;
    EntityId m_activeCanvas = kNullEntity;
    FitMode m_fitMode;
    SubdivisionMode m_subdivisionMode = SubdivisionMode::FULL;
    RotationPivotMode m_rotationPivotMode = RotationPivotMode::CAMERA_CENTER;
    // Depth-aware default-pivot latch and its update policy. Only the iso DEPTH
    // and a view offset are latched — the focus POINT is re-derived from the
    // live cameraIso on every read (see getDefaultRotationPivotFocus), which is
    // what keeps IRMath::cameraMoveRelativeToYaw's pan identity true. The
    // policy itself lives in DefaultPivotLatch so it is testable with no GPU;
    // this class owns only the readback it admits.
    DefaultPivotLatch m_defaultPivotLatch;
    detail::SpatialPivotState m_spatialPivotState;
    bool defaultPivotOwnsDepth() const;
    bool m_hoveredTrixelVisible = true;
    struct PresentedPickProducer {
        double cursorSampleSeconds_ = 0.0;
        std::uint64_t frameId_ = 0;
        ivec2 cursorPixel_{};
    };
    static constexpr int kMaxPresentedPickSlots = 8;
    detail::GpuReadbackRing<PresentedPickProducer, kMaxPresentedPickSlots> m_presentedPickRing;
    std::array<Buffer *, kMaxPresentedPickSlots> m_presentedPickBuffers{};
    PresentedPickHistory m_presentedPickHistory;
    std::function<void(ivec2, Buffer *)> m_presentedPickQueryCallback;
    detail::PresentedPickQuery m_presentedPickQuery;
    Buffer *m_presentedPickQueryBuffer = nullptr;
    std::chrono::steady_clock::time_point m_presentedPickQueryRequestedAt{};
    std::uint64_t m_lastStalePickInputTick = 0;
    std::uint64_t m_stalePickInputTicks = 0;
    bool m_presentedPickPreviousCompletedFault = false;
    double m_pickInputPollSeconds = 0.0;
    double m_cursorSampleSeconds = 0.0;
    std::uint64_t m_lastPickAgeInputTick = 0;
    bool m_recordPickAge = false;
    std::vector<float> m_pickAgeMs;
    void drainCompletedMouseTrixelPicks();
    int m_voxelRenderSubdivisions = 1;
    // Unit vector pointing from surfaces toward the sun. Default is a
    // mostly-overhead pose with a small -X / -Y tilt: those are the
    // outward-normal directions of the visible X_FACE / Y_FACE in iso
    // view (see `faceOutwardNormal` in ir_iso_common.glsl), so the dot
    // product produces brightness Z > X > Y, recovering the visual feel
    // of the old hardcoded per-face brightness multiplier (Z=1.25, X=1.0,
    // Y=0.75). Creations override via setSunDirection() per frame or at
    // init. Consumed by the COMPUTE_SUN_SHADOW pass each frame.
    // Component breakdown after normalize: |z|≈0.93 (top brightest),
    // |x|≈0.30, |y|≈0.20 — every face has at least 0.4 ambient floor.
    vec3 m_sunDirection = vec3(-0.3f, -0.2f, -0.93f);
    float m_sunIntensity = 1.0f;
    float m_sunAmbient = 0.4f;
    bool m_sunShadowsEnabled = true;
    bool m_aoEnabled = true;
    bool m_voxelOcclusionCullEnabled = true;
    // Per-voxel Hi-Z occlusion refine, layered on the chunk pre-pass above. On
    // by default, but only active when the chunk cull is enabled (the
    // per-voxel test shares getVoxelOcclusionCullEnabled()'s gate). Flip it off
    // (--no-per-voxel-occlusion) to isolate the chunk cull's contribution for the
    // cull-with-per-voxel versus cull-without-per-voxel comparison.
    bool m_voxelPerVoxelOcclusionEnabled = true;
    DebugOverlayMode m_debugOverlayMode = DebugOverlayMode::NONE;
    bool m_depthColorDebugOn = false;
    float m_depthColorDebugExtent = 0.0f;
    bool m_hdrEnabled = false;
    float m_hdrExposure = 1.0f;
    float m_skyIntensity = 0.0f;
    vec3 m_skyColor = vec3(0.5f, 0.7f, 1.0f);

    void initRenderingSystems();
    void initRenderingResources();
    void updateOutputResolution();

    ivec2 calcOutputScaleByMode();

    // Destroy + recreate the GUI canvas textures at `newSize` and update its
    // C_SizeTriangles. Shared by setGuiScale and setGuiCanvasFullResolution.
    void resizeGuiCanvas(ivec2 newSize);
    // Stamps the GUI canvas's display layout: lattice triangles for the iso
    // (2:1) texels of a main-canvas-derived GUI canvas, rectangular texels at
    // full framebuffer resolution. No voxel pass rasters this canvas, so
    // nothing restamps it.
    void stampGuiCanvasSampleLayout();
};

} // namespace IRRender

#endif /* RENDER_MANAGER_H */
