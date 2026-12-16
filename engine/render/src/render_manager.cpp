#include <irreden/ir_render.hpp>

#include <irreden/ir_window.hpp>

#include <irreden/render/render_manager.hpp>
#include <irreden/render/vao.hpp>
#include <irreden/render/vertex_attributes.hpp>

#include <irreden/render/entities/entity_voxel_pool_canvas.hpp>
#include <irreden/render/entities/entity_trixel_canvas.hpp>
#include <irreden/render/entities/entity_framebuffer.hpp>

#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_texture_scroll.hpp>
#include <irreden/render/components/component_trixel_framebuffer.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>
#include <irreden/render/components/component_window_sized_gui.hpp>
#include <irreden/render/components/component_canvas_draw_layer.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/input/systems/system_input_key_mouse.hpp>

#include <irreden/common/components/component_position_2d_iso.hpp>
#include <irreden/common/components/component_size_triangles.hpp>
#include <irreden/common/components/component_persistent.hpp>
#include <irreden/common/components/component_tags_all.hpp>
#include <irreden/update/components/component_velocity_2d_iso.hpp>
#include <irreden/render/components/component_camera.hpp>

#include <algorithm>
#include <cmath>

namespace IRRender {

RenderManager::RenderManager(
        ivec2 gameResolution,
        FitMode fitMode
    )
    :   m_renderImpl{createRenderer()}
    ,   m_globalConstantsGLSL{

        }
    ,   m_bufferUniformConstantsGLSL{
            &m_globalConstantsGLSL,
            sizeof(GlobalConstantsGLSL),
            BUFFER_STORAGE_NONE,
            BufferTarget::UNIFORM,
            kBufferIndex_GlobalConstantsGLSL
        }
    ,   m_mainFramebuffer{
            IREntity::createEntity<kFramebuffer>(
                "mainFramebuffer",
                gameResolution,
                IRConstants::kSizeExtraPixelBuffer
            )
        }
    ,   m_mainCanvas{
            IREntity::createEntity<kVoxelPoolCanvas>(
                "main",
                IRRender::VoxelPoolConfig::getSize(),
                IRMath::gameResolutionToSize2DIso(
                    gameResolution + IRConstants::kSizeExtraPixelBuffer
                ),
                m_mainFramebuffer
            )
        }
    ,   m_backgroundCanvas{
            IREntity::createEntity<kTrixelCanvas>(
                "background",
                IREntity::getComponent<C_SizeTriangles>(m_mainCanvas).size_,
                m_mainFramebuffer
            )
        }
    ,   m_guiCanvas{
            IREntity::createEntity<kTrixelCanvas>(
                "gui",
                IREntity::getComponent<C_SizeTriangles>(m_mainCanvas).size_ / ivec2(m_guiScale),
                m_mainFramebuffer
            )
        }
    // ,   m_playerCanvas{
    //         IRECS::createEntity<kVoxelPoolCanvas>(
    //             "player",
    //             ivec2(
    //                 IRConstants::kScreenTrixelMaxCanvasSizeWithBuffer
    //             ),
    //             IRConstants::kVoxelPoolSize / ivec3(2),
    //             IRConstants::kGameResolution,
    //             IRConstants::kSizeExtraPixelBuffer
    //         )
    //     }
    ,   m_camera{
            createEntity(
                C_Camera{},
                C_Position2DIso{
                    vec2(0.0f, 0.0f)
                },
                C_Velocity2DIso{
                    vec2(0.0f, 0.0f)
                },
                C_ZoomLevel{1.0f},
                C_CameraZoomFrameState{}
            )
        }
    ,   m_viewport{0}
    ,   m_windowExtentPoints{0}
    ,   m_gameResolution{gameResolution}
    ,   m_outputResolution{0}
    ,   m_outputScaleFactor{1}
    ,   m_fitMode{fitMode}
    // ,   m_bufferVoxelPositions{
    //         nullptr,
    //         IRConstants::kMaxSingleVoxels * sizeof(C_Position3D),
    //         GL_DYNAMIC_STORAGE_BIT,
    //         GL_SHADER_STORAGE_BUFFER,
    //         kBufferIndex_SingleVoxelPositions
    //     }
    // ,   m_bufferVoxelColors{
    //         nullptr,
    //         IRConstants::kMaxSingleVoxels * sizeof(C_Voxel),
    //         GL_DYNAMIC_STORAGE_BIT,
    //         GL_SHADER_STORAGE_BUFFER,
    //         kBufferIndex_SingleVoxelColors
    //     }
    {
    IRE_LOG_INFO("Fit mode: {}", static_cast<int>(fitMode));
    IRE_LOG_INFO(
        "Voxel pool: edge={} ({} voxels)",
        IRRender::VoxelPoolConfig::getEdge(),
        IRRender::VoxelPoolConfig::getTotalSize()
    );
    m_renderImpl->init();
    IREntity::setName(m_camera, "camera");

    // The renderer's camera and framebuffer/canvas entities are normal,
    // non-singleton ECS entities. Tag them C_Persistent so a scene-transition
    // IREntity::resetGameplay() spares them — without the tag they'd be torn
    // down on the first reset and the render context would break.
    IREntity::setComponent(m_camera, C_Persistent{});
    IREntity::setComponent(m_mainFramebuffer, C_Persistent{});
    IREntity::setComponent(m_mainCanvas, C_Persistent{});
    IREntity::setComponent(m_backgroundCanvas, C_Persistent{});
    IREntity::setComponent(m_guiCanvas, C_Persistent{});
    // IRECS::setComponent(
    //     m_backgroundCanvas,
    //     C_TextureScrollPosition{
    //         vec2(0.0f)
    //     }
    // );
    // IRECS::setComponent(
    //     m_backgroundCanvas,
    //     C_TextureScrollVelocity{}
    // );
    // IRECS::setComponent(
    //     m_backgroundCanvas,
    //     C_TriangleCanvasBackground{
    //         BackgroundTypes::kGradientRandom,
    //         colorPalette,
    //         ivec2(IRConstants::kScreenTrixelMaxCanvasSize) /
    //             ivec2(2)
    //     }
    // );
    // m_canvasMap["background"] = m_backgroundCanvas;
    m_canvasMap["background"] = m_backgroundCanvas;
    m_canvasMap["main"] = m_mainCanvas;
    m_canvasMap["gui"] = m_guiCanvas;
    // m_canvasMap["player"] = m_playerCanvas;

    IREntity::setComponent(m_guiCanvas, C_GuiCanvas{});
    stampGuiCanvasSampleLayout();
    IREntity::setComponent(
        m_guiCanvas,
        C_TrixelCanvasRenderBehavior{
            false, // useCameraPositionIso
            false, // useCameraZoom
            false, // applyRenderSubdivisions
            false, // mouseHoverEnabled
            false, // usePixelPerfectCameraOffset
            0.0f,  // parityOffsetIsoX
            0.0f,  // parityOffsetIsoY
            0.0f,  // staticPixelOffsetX
            0.0f   // staticPixelOffsetY
        }
    );

    m_activeCanvas = m_mainCanvas;

    // The main world canvas's per-axis trixel canvases (smooth camera Z-yaw,
    // documented in docs/design/per-axis-trixel-canvas-rotation.md) are bundled on
    // every voxel-pool canvas by Prefab<kVoxelPoolCanvas>. Their GPU textures
    // stay allocated lazily — the main canvas's only while the camera sits at a
    // non-cardinal residual yaw (syncAllocationToCameraYaw) — so a static /
    // cardinal scene pays nothing (the byte-identical fast path). Detached
    // entities no longer use the per-axis machinery: detached SO(3) renders
    // through the re-voxelize path, not per-axis forward scatter.

    initRenderingResources();
    initRenderingSystems();
    g_renderManager = this;
    IRE_LOG_INFO("Created renderer.");
}

RenderManager::~RenderManager() {
    if (g_renderManager == this) {
        g_renderManager = nullptr;
    }
}

void RenderManager::setPresentedPickPreviousCompletedFault(bool enabled) {
    m_presentedPickPreviousCompletedFault = enabled;
}

void RenderManager::publishMouseTrixelPick(Buffer *hoverBuffer) {
    const int slot = m_presentedPickRing.write(
        IRRender::device()->submissionSerial(),
        {m_cursorSampleSeconds,
         IRRender::device()->presentingFrameId(),
         IRRender::mouseMainFramebufferPixel()}
    );
    if (m_presentedPickBuffers[static_cast<std::size_t>(slot)] == nullptr) {
        m_presentedPickBuffers[static_cast<std::size_t>(slot)] = IRRender::createResource<Buffer>(
                                                                     nullptr,
                                                                     sizeof(HoveredEntityIdLayout),
                                                                     BUFFER_STORAGE_DYNAMIC
        )
                                                                     .second;
    }
    IRRender::device()->memoryBarrier(BarrierType::BUFFER_UPDATE);
    IRRender::device()->copyBufferSubData(
        hoverBuffer,
        0,
        m_presentedPickBuffers[static_cast<std::size_t>(slot)],
        0,
        sizeof(HoveredEntityIdLayout)
    );
}

void RenderManager::drainCompletedMouseTrixelPicks() {
    m_presentedPickRing.drainCompleted(
        IRRender::device()->completedSubmissionSerial(),
        [this](int slot, const PresentedPickProducer &producer) {
            PresentedPickRecord record;
            m_presentedPickBuffers[static_cast<std::size_t>(slot)]
                ->getSubData(0, sizeof(record.layout_), &record.layout_);
            record.cursorSampleSeconds_ = producer.cursorSampleSeconds_;
            record.frameId_ = producer.frameId_;
            record.cursorPixel_ = producer.cursorPixel_;
            m_presentedPickHistory.accept(record);
        }
    );
}

void RenderManager::setMouseTrixelPickQuery(std::function<void(ivec2, Buffer *)> query) {
    m_presentedPickQueryCallback = std::move(query);
}

bool RenderManager::requestMouseTrixelPickQuery(std::uint64_t frameId, ivec2 cursorPixel) {
    if (!m_presentedPickQueryCallback || frameId == 0) {
        return false;
    }
    if (m_presentedPickQuery.cancelled_ && m_presentedPickQuery.submitted_ &&
        IRRender::device()->completedSubmissionSerial() >= m_presentedPickQuery.submissionSerial_) {
        m_presentedPickQuery.submitted_ = false;
        m_presentedPickQuery.cancelled_ = false;
    }
    if (m_presentedPickQuery.cancelled_) {
        return false;
    }
    if ((m_presentedPickQuery.queued_ || m_presentedPickQuery.submitted_ ||
         m_presentedPickQuery.ready_) &&
        m_presentedPickQuery.frameId_ == frameId &&
        m_presentedPickQuery.cursorPixel_ == cursorPixel) {
        return true;
    }
    if (m_presentedPickQuery.queued_ || m_presentedPickQuery.submitted_) {
        return false;
    }
    if (m_presentedPickQuery.buffer_ == nullptr) {
        m_presentedPickQuery.buffer_ =
            IRRender::createResource<Buffer>(
                nullptr,
                sizeof(HoveredEntityIdLayout),
                BUFFER_STORAGE_DYNAMIC | BUFFER_STORAGE_MAP_READ | BUFFER_STORAGE_MAP_PERSISTENT |
                    BUFFER_STORAGE_MAP_COHERENT
            )
                .second;
    }
    m_presentedPickQuery.frameId_ = frameId;
    m_presentedPickQuery.cursorPixel_ = cursorPixel;
    m_presentedPickQuery.requestedAt_ = std::chrono::steady_clock::now();
    m_presentedPickQuery.queued_ = true;
    m_presentedPickQuery.submitted_ = false;
    m_presentedPickQuery.ready_ = false;
    m_presentedPickQuery.cancelled_ = false;
    IRInput::InputManager &input = IRInput::getInputManager();
    if (m_lastStalePickInputTick == input.inputTick() && m_stalePickInputTicks > 0) {
        --m_stalePickInputTicks;
    }
    return true;
}

void RenderManager::cancelMouseTrixelPickQuery(std::uint64_t frameId, ivec2 cursorPixel) {
    if (m_presentedPickQuery.frameId_ != frameId ||
        m_presentedPickQuery.cursorPixel_ != cursorPixel) {
        return;
    }
    m_presentedPickQuery.ready_ = false;
    if (m_presentedPickQuery.queued_) {
        m_presentedPickQuery.queued_ = false;
        return;
    }
    m_presentedPickQuery.cancelled_ = m_presentedPickQuery.submitted_;
}

void RenderManager::prepareMouseTrixelPickQuery() {
    if (!m_presentedPickQuery.queued_ || !m_presentedPickQueryCallback) {
        return;
    }
    IRRender::device()->prepareFrameCommands();
    m_presentedPickQueryCallback(m_presentedPickQuery.cursorPixel_, m_presentedPickQuery.buffer_);
    m_presentedPickQuery.submissionSerial_ = IRRender::device()->submissionSerial();
    m_presentedPickQuery.queued_ = false;
    m_presentedPickQuery.submitted_ = true;
}

bool RenderManager::takeMouseTrixelPickQuery(
    std::uint64_t frameId, ivec2 cursorPixel, MouseTrixelPick &result, double &delayMs
) {
    if (m_presentedPickQuery.submitted_ &&
        IRRender::device()->completedSubmissionSerial() >= m_presentedPickQuery.submissionSerial_) {
        if (m_presentedPickQuery.cancelled_) {
            m_presentedPickQuery.submitted_ = false;
            m_presentedPickQuery.cancelled_ = false;
            return false;
        }
        m_presentedPickQuery.buffer_->getSubData(
            0,
            sizeof(m_presentedPickQuery.record_.layout_),
            &m_presentedPickQuery.record_.layout_
        );
        m_presentedPickQuery.record_.frameId_ = m_presentedPickQuery.frameId_;
        m_presentedPickQuery.record_.cursorPixel_ = m_presentedPickQuery.cursorPixel_;
        m_presentedPickQuery.submitted_ = false;
        m_presentedPickQuery.ready_ = true;
    }
    if (!m_presentedPickQuery.ready_ || m_presentedPickQuery.frameId_ != frameId ||
        m_presentedPickQuery.cursorPixel_ != cursorPixel) {
        return false;
    }
    result = resolvePresentedPick(
        &m_presentedPickQuery.record_,
        cursorPixel,
        [](IREntity::EntityId entity) {
            return IREntity::entityExists(entity) &&
                   !IREntity::getEntityManager().isMarkedForDeletion(entity);
        }
    );
    delayMs = std::chrono::duration<double, std::milli>(
                  std::chrono::steady_clock::now() - m_presentedPickQuery.requestedAt_
    )
                  .count();
    m_presentedPickQuery.ready_ = false;
    return true;
}

MouseTrixelPick RenderManager::mouseTrixelPick() {
    drainCompletedMouseTrixelPicks();
    const ivec2 currentCursor = IRRender::mouseMainFramebufferPixel();
    MouseTrixelPick result = resolveServedPick(
        m_presentedPickHistory,
        m_presentedPickPreviousCompletedFault,
        currentCursor,
        [](IREntity::EntityId entity) {
            return IREntity::entityExists(entity) &&
                   !IREntity::getEntityManager().isMarkedForDeletion(entity);
        }
    );
    IRInput::InputManager &input = IRInput::getInputManager();
    if (result.stale_ && input.currentEvent() == IRTime::Events::INPUT &&
        input.inputTick() != m_lastStalePickInputTick) {
        m_lastStalePickInputTick = input.inputTick();
        ++m_stalePickInputTicks;
    }
    if (m_recordPickAge && result.frameId_ != 0 && input.currentEvent() == IRTime::Events::INPUT &&
        input.inputTick() != m_lastPickAgeInputTick) {
        m_lastPickAgeInputTick = input.inputTick();
        const auto *record = m_presentedPickHistory.served(m_presentedPickPreviousCompletedFault);
        m_pickAgeMs.push_back(
            static_cast<float>((m_pickInputPollSeconds - record->cursorSampleSeconds_) * 1000.0)
        );
    }
    return result;
}

void RenderManager::recordPickInputPoll(double seconds) {
    m_pickInputPollSeconds = seconds;
}

const std::vector<float> &RenderManager::pickAgeAtDispatchMs() const {
    return m_pickAgeMs;
}

std::uint64_t RenderManager::newestCompletedMouseTrixelPickFrameId() {
    drainCompletedMouseTrixelPicks();
    return m_presentedPickHistory.newestFrameId();
}

void RenderManager::resetMouseTrixelPickStats(bool enabled) {
    m_recordPickAge = enabled;
    m_lastPickAgeInputTick = 0;
    m_pickAgeMs.clear();
    m_pickAgeMs.reserve(1024);
    m_lastStalePickInputTick = 0;
    m_stalePickInputTicks = 0;
}

std::uint64_t RenderManager::staleMouseTrixelPickInputTicks() const {
    return m_stalePickInputTicks;
}

void RenderManager::beginFrame() {
    m_cursorSampleSeconds = steadyClockSeconds();
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_RENDER);

    IRWindow::getFramebufferSize(m_viewport);
    IRWindow::getWindowSize(m_windowExtentPoints);
    if (m_viewport != m_gameResolution && m_viewport.x > 0 && m_viewport.y > 0 &&
        IREntity::getComponentOptional<C_WindowSizedGui>(m_guiCanvas)) {
        auto &target = IREntity::getComponent<C_TrixelCanvasFramebuffer>(m_mainFramebuffer);
        target.onDestroy();
        target = C_TrixelCanvasFramebuffer{m_viewport, IRConstants::kSizeExtraPixelBuffer};
        m_gameResolution = m_viewport;
        const ivec2 pixels = target.getResolutionPlusBuffer();
        const ivec2 size = m_guiFullResolution
                               ? pixels
                               : ivec2(IRMath::gameResolutionToSize2DIso(pixels)) / m_guiScale;
        resizeGuiCanvas(IRMath::max(size, ivec2(1)));
        // Screen-aligned drawing layers use the entire framebuffer. Leave
        // authored voxel pools and independent preview canvases untouched.
        const ivec2 layerSize = IRMath::gameResolutionToSize2DIso(pixels);
        for (const auto &[name, canvas] : m_canvasMap) {
            if (!IREntity::getComponentOptional<C_CanvasDrawLayer>(canvas)) {
                continue;
            }
            auto &dimensions = IREntity::getComponent<C_SizeTriangles>(canvas).size_;
            if (dimensions != layerSize) {
                auto &textures = IREntity::getComponent<C_TriangleCanvasTextures>(canvas);
                textures.onDestroy();
                textures = C_TriangleCanvasTextures{layerSize};
                textures.renderedSampleLayout_ = TrixelSampleLayout::LOCAL_TRIANGLES;
                dimensions = layerSize;
            }
        }
    }
    updateOutputResolution();
    updateDefaultRotationPivotFocus();
    IRRender::device()->beginFrame();
}

void RenderManager::renderFrame() {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_RENDER);

    IRSystem::executePipeline(IRTime::Events::RENDER);
}

void RenderManager::presentFrame() {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_RENDER);

    IRRender::device()->present();
}

VoxelPoolAllocation RenderManager::allocateVoxels(unsigned int numVoxels, std::string canvasName) {
    auto it = m_canvasMap.find(canvasName);
    IR_ASSERT(it != m_canvasMap.end(), "Canvas not found: {}", canvasName);
    auto poolOpt = IREntity::getComponentOptional<C_VoxelPool>(it->second);
    IR_ASSERT(poolOpt.has_value(), "Canvas has no VoxelPool: {}", canvasName);
    return (*poolOpt.value()).allocateVoxels(numVoxels);
}

vec2 RenderManager::getCameraPosition2DIso() const {
    return IREntity::getComponent<C_Position2DIso>(m_camera).pos_;
}

vec2 RenderManager::getTriangleStepSizeScreen() const {
    return IRMath::calcTriangleStepSizeScreen(getCameraZoom(), m_outputScaleFactor);
}

vec2 RenderManager::getTriangleStepSizeGameResolution() const {
    return IRMath::calcTriangleStepSizeGameResolution(getCameraZoom());
}

vec2 RenderManager::getCameraZoom() const {
    return IREntity::getComponent<C_ZoomLevel>(m_camera).zoom_;
}

void RenderManager::setSubdivisionMode(SubdivisionMode mode) {
    m_subdivisionMode = mode;
}

SubdivisionMode RenderManager::getSubdivisionMode() const {
    return m_subdivisionMode;
}

void RenderManager::setRotationPivotMode(RotationPivotMode mode) {
    m_rotationPivotMode = mode;
}

RotationPivotMode RenderManager::getRotationPivotMode() const {
    return m_rotationPivotMode;
}

void RenderManager::setRotationPivotFocus(vec3 focusWorld) {
    const bool preserveView = IRPrefab::Camera::isSpatialViewEnabled() &&
                              m_rotationPivotMode == RotationPivotMode::CAMERA_CENTER;
    const vec2 previous = preserveView ? IRRender::getEffectiveCameraIso() : vec2(0.0f);
    m_spatialPivotState.setFocus(focusWorld);
    if (preserveView)
        setCameraPosition2DIso(
            detail::SpatialPivotState::cameraIsoPreservingView(
                previous,
                focusWorld,
                IRPrefab::Camera::getViewRotation()
            )
        );
}

void RenderManager::clearRotationPivotFocus() {
    m_spatialPivotState.clearFocus(IRPrefab::Camera::isSpatialViewEnabled());
}

void RenderManager::reseedSpatialDefaultRotationPivotFocus() {
    m_spatialPivotState.reseedDefault(m_defaultPivotLatch.focus(getViewCenterIso()));
}

bool RenderManager::hasRotationPivotFocus() const {
    return m_spatialPivotState.hasFocus();
}

vec3 RenderManager::getRotationPivotFocus() const {
    return m_spatialPivotState.focus();
}

vec2 RenderManager::getCanvasCenterIso() const {
    // The iso coordinate the main framebuffer's center texel displays — the
    // texel the default-pivot readback samples — so a point acquired from it
    // projects back onto that same texel. The canvas store's
    // trixelOriginOffsetZ1 origin carries a (-1,-1) lattice alignment that is
    // not a screen offset (the per-axis scatter anchors on canvasSize/2 for the
    // same reason); built on it, this lands one iso unit per axis off the
    // center texel at every zoom.
    const ivec2 canvasSize = getMainCanvasSizeTriangles();
    return vec2(canvasSize) * 0.5f - vec2(IRMath::trixelOriginOffsetX1(canvasSize));
}

vec2 RenderManager::getViewCenterIso() const {
    // A world point W lands at screen center when `pos3DtoPos2DIso(W) +
    // cameraIso == canvasCenterIso`, so the iso coordinate to invert is
    // `canvasCenterIso - cameraIso`.
    return getCanvasCenterIso() - getCameraPosition2DIso();
}

vec3 RenderManager::getDefaultRotationPivotFocus() const {
    if (IRPrefab::Camera::isSpatialViewEnabled() && m_spatialPivotState.hasDefault())
        return m_spatialPivotState.defaultFocus();
    // The anchor under the viewport center — the POINT is derived live from
    // the current camera, only the DEPTH and the view offset are held. That
    // split is load-bearing, not a style choice: `isoPixelToPos3D`'s depth
    // parameter shifts along (1,1,1), which projects to (0,0), so the focus
    // tracks `cameraIso` one-for-one at every latched depth, and
    // `d getEffectiveCameraIso() / d cameraIso` stays exactly the transform
    // `IRMath::cameraMoveRelativeToYaw` pre-compensates a pan by.
    // Latching F as a bare WORLD POINT instead freezes it against cameraIso,
    // that derivative collapses to the identity, and interactive pan at any
    // non-zero yaw moves content in the wrong direction.
    return m_defaultPivotLatch.focus(getViewCenterIso());
}

vec2 RenderManager::getSpatialEffectiveCameraIso() const {
    const vec3 defaultFocusFallback =
        m_spatialPivotState.hasFocus() || m_spatialPivotState.hasDefault()
            ? vec3(0.0f)
            : m_defaultPivotLatch.focus(getViewCenterIso());
    return m_spatialPivotState.effectiveCameraIso(
        getCameraPosition2DIso(),
        defaultFocusFallback,
        IRPrefab::Camera::getViewRotation()
    );
}

vec2 RenderManager::getDefaultPivotViewOffsetIso() const {
    return m_defaultPivotLatch.viewOffsetIso();
}

float RenderManager::getViewReferenceHeight() const {
    if (m_rotationPivotMode == RotationPivotMode::ORIGIN) {
        return 0.0f;
    }
    if (IRPrefab::Camera::isSpatialViewEnabled())
        return m_spatialPivotState.hasFocus() ? m_spatialPivotState.focus().z
                                              : getDefaultRotationPivotFocus().z;
    return m_spatialPivotState.hasFocus() ? m_spatialPivotState.focus().z
                                          : m_defaultPivotLatch.surfaceHeight();
}

void RenderManager::stampDefaultPivotSourceFrame() {
    if (IRPrefab::Camera::isSpatialViewEnabled())
        return;
    const vec2 cameraIso = getCameraPosition2DIso();
    const float visualYaw = IRPrefab::Camera::getYaw();
    const DefaultPivotSourceFrame frame{
        visualYaw,
        IRPrefab::Camera::computeYawSplit(visualYaw).second,
        cameraIso,
        IRRender::getEffectiveCameraIso(),
        getCanvasCenterIso(),
        getVoxelRenderEffectiveSubdivisions()
    };
    m_defaultPivotLatch.stampSourceFrame(frame, defaultPivotOwnsDepth());
}

bool RenderManager::defaultPivotOwnsDepth() const {
    // ORIGIN mode ignores the focus entirely and an explicit
    // setRotationPivotFocus overrides it, so only the DEFAULT CAMERA_CENTER
    // pivot may pay a readback or source one.
    return m_rotationPivotMode == RotationPivotMode::CAMERA_CENTER &&
           !m_spatialPivotState.hasFocus();
}

void RenderManager::updateDefaultRotationPivotFocus() {
    IR_PROFILE_FUNCTION(IR_PROFILER_COLOR_RENDER);
    if (IRPrefab::Camera::isSpatialViewEnabled()) {
        if (!m_spatialPivotState.hasDefault())
            reseedSpatialDefaultRotationPivotFocus();
        return;
    }
    m_spatialPivotState.discardDefault();

    // Observed in EVERY pivot mode, ahead of the mode gate, so the settle state
    // tracks every frame. The whole decision — the gesture-start edge, and
    // whether the previous frame left a usable source stamp — is
    // DefaultPivotLatch's.
    if (!m_defaultPivotLatch.observeFrame(IRPrefab::Camera::getYaw(), defaultPivotOwnsDepth())) {
        return;
    }

    // The framebuffer texel under the viewport center, the one
    // getCanvasCenterIso describes. The attachment still holds the PREVIOUS
    // frame — the one the source stamp describes.
    const IRRender::CompositeDepthSample sample =
        IRRender::readbackCompositeDepth(IRRender::getMainFramebufferCenterPixel());
    const IRRender::DecodedCompositeDepth decoded = IRRender::decodeCompositeDepth(sample.rawDist_);
    // Background (depth clear at the far plane) and any foreground-tier
    // fragment hold the previous anchor. A foreground-tier hit is a
    // screen-locked / priority overlay whose encoded depth is a reserved band
    // code, NOT a world iso depth, so acquiring it would pin the pivot to a
    // meaningless world point.
    if (!sample.valid_ || sample.normDepth_ >= IRRender::kBackgroundNormDepthThreshold ||
        decoded.tier_ != 0) {
        return;
    }
    m_defaultPivotLatch.acquire(static_cast<float>(decoded.iso_));
}

void RenderManager::setVoxelRenderSubdivisions(int subdivisions) {
    m_voxelRenderSubdivisions = IRMath::max(1, subdivisions);
}

int RenderManager::getVoxelRenderSubdivisions() const {
    return m_voxelRenderSubdivisions;
}

int RenderManager::getVoxelRenderEffectiveSubdivisions() const {
    // The main camera alone takes the round-up rule, and only under its
    // continuous policy; a secondary viewport's zoom stays on NEAREST below.
    return voxelRenderEffectiveSubdivisions(
        m_subdivisionMode,
        m_voxelRenderSubdivisions,
        getCameraZoom(),
        IREntity::getComponent<C_Camera>(m_camera).continuousZoom_ ? ZoomDensityRounding::UP
                                                                   : ZoomDensityRounding::NEAREST
    );
}

int RenderManager::getVoxelRenderEffectiveSubdivisionsForZoom(vec2 zoom) const {
    return voxelRenderEffectiveSubdivisions(
        m_subdivisionMode,
        m_voxelRenderSubdivisions,
        zoom,
        ZoomDensityRounding::NEAREST
    );
}

void RenderManager::setCameraZoom(float zoom) {
    const bool continuous = IREntity::getComponent<C_Camera>(m_camera).continuousZoom_;
    IREntity::setComponent(
        m_camera,
        C_ZoomLevel{IRPrefab::Camera::resolveZoomRequest(zoom, continuous)}
    );
}

void RenderManager::setCameraPosition2DIso(vec2 pos) {
    IREntity::setComponent(m_camera, C_Position2DIso{pos});
    IREntity::setComponent(m_camera, C_Velocity2DIso{vec2(0.0f, 0.0f)});
}

void RenderManager::zoomMainBackgroundPatternIn() {
    auto zoomLevel = IREntity::getComponentOptional<C_ZoomLevel>(m_backgroundCanvas);
    if (!zoomLevel.has_value()) {
        IREntity::setComponent(m_backgroundCanvas, C_ZoomLevel{1.0f});
        zoomLevel = IREntity::getComponentOptional<C_ZoomLevel>(m_backgroundCanvas);
        if (!zoomLevel.has_value()) {
            return;
        }
    }
    (*zoomLevel.value()).zoomIn();
}

void RenderManager::zoomMainBackgroundPatternOut() {
    auto zoomLevel = IREntity::getComponentOptional<C_ZoomLevel>(m_backgroundCanvas);
    if (!zoomLevel.has_value()) {
        IREntity::setComponent(m_backgroundCanvas, C_ZoomLevel{1.0f});
        zoomLevel = IREntity::getComponentOptional<C_ZoomLevel>(m_backgroundCanvas);
        if (!zoomLevel.has_value()) {
            return;
        }
    }
    (*zoomLevel.value()).zoomOut();
}

void RenderManager::deallocateVoxels(size_t startIndex, size_t size, std::string canvasName) {
    auto it = m_canvasMap.find(canvasName);
    if (it == m_canvasMap.end()) {
        return;
    }
    if (!IREntity::entityExists(it->second)) {
        return;
    }
    auto poolOpt = IREntity::getComponentOptional<C_VoxelPool>(it->second);
    if (!poolOpt.has_value()) {
        return;
    }
    (*poolOpt.value()).deallocateVoxels(startIndex, size);
}

namespace {
// Shared lookup for the active-mask routes below — same shape as
// deallocateVoxels but returning the pool so the call site can route
// to whichever mask helper it needs.
C_VoxelPool *lookupPoolForMaskOp(
    const std::unordered_map<std::string, EntityId> &canvasMap, const std::string &canvasName
) {
    auto it = canvasMap.find(canvasName);
    if (it == canvasMap.end() || !IREntity::entityExists(it->second)) {
        return nullptr;
    }
    auto poolOpt = IREntity::getComponentOptional<C_VoxelPool>(it->second);
    if (!poolOpt.has_value()) {
        return nullptr;
    }
    return &(*poolOpt.value());
}
} // namespace

void RenderManager::markVoxelPoolRangeActive(
    size_t startIndex, size_t count, std::string canvasName
) {
    if (auto *pool = lookupPoolForMaskOp(m_canvasMap, canvasName)) {
        pool->setActiveMaskRange(startIndex, count);
    }
}

void RenderManager::markVoxelPoolRangeInactive(
    size_t startIndex, size_t count, std::string canvasName
) {
    if (auto *pool = lookupPoolForMaskOp(m_canvasMap, canvasName)) {
        pool->clearActiveMaskRange(startIndex, count);
    }
}

void RenderManager::markVoxelPoolVoxelActive(
    size_t voxelIndex, bool active, std::string canvasName
) {
    if (auto *pool = lookupPoolForMaskOp(m_canvasMap, canvasName)) {
        if (active) {
            pool->setActiveBit(voxelIndex);
        } else {
            pool->clearActiveBit(voxelIndex);
        }
    }
}

void RenderManager::resyncVoxelPoolRangeFromColors(
    size_t startIndex, size_t count, std::string canvasName
) {
    if (auto *pool = lookupPoolForMaskOp(m_canvasMap, canvasName)) {
        pool->resyncActiveMaskFromColors(startIndex, count);
    }
}

EntityId RenderManager::getCanvas(std::string canvasName) {
    return m_canvasMap[canvasName];
}

EntityId RenderManager::createCanvas(
    std::string name, ivec3 voxelPoolSize, ivec2 trixelSize, EntityId framebuffer
) {
    EntityId fb = framebuffer;
    if (fb == EntityId{}) {
        fb = m_mainFramebuffer;
    }
    EntityId canvas = IREntity::createEntity<kVoxelPoolCanvas>(name, voxelPoolSize, trixelSize, fb);
    m_canvasMap[name] = canvas;
    return canvas;
}

bool RenderManager::hasCanvas(const std::string &name) const {
    return m_canvasMap.find(name) != m_canvasMap.end();
}

void RenderManager::registerCanvas(const std::string &name, EntityId canvas) {
    IR_ASSERT(!hasCanvas(name), "registerCanvas: a canvas named {} exists", name);
    m_canvasMap[name] = canvas;
}

void RenderManager::setActiveCanvas(const std::string &name) {
    auto it = m_canvasMap.find(name);
    IR_ASSERT(it != m_canvasMap.end(), "Canvas not found: {}", name);
    m_activeCanvas = it->second;
}

EntityId RenderManager::getActiveCanvasEntity() const {
    return m_activeCanvas;
}

ivec2 RenderManager::getMainCanvasSizeTriangles() const {
    return IREntity::getComponent<C_SizeTriangles>(m_mainCanvas).size_;
}

void RenderManager::initRenderingResources() {
    Buffer *vertexBuffer = IRRender::createResource<Buffer>(
                               IRShapes2D::kQuadVertices,
                               sizeof(IRShapes2D::kQuadVertices),
                               0
    )
                               .second;
    Buffer *indexBuffer = IRRender::createResource<Buffer>(
                              IRShapes2D::kQuadIndices,
                              sizeof(IRShapes2D::kQuadIndices),
                              0
    )
                              .second;
    IRRender::createNamedResource<VAO>("QuadVAO", vertexBuffer, indexBuffer, 1, &kAttrFloat2);

    Buffer *vertexBufferTextured = IRRender::createResource<Buffer>(
                                       IRShapes2D::k2DQuadTextured,
                                       sizeof(IRShapes2D::k2DQuadTextured),
                                       0
    )
                                       .second;
    IRRender::createNamedResource<VAO>(
        "QuadVAOArrays",
        vertexBufferTextured,
        static_cast<const Buffer *>(nullptr),
        2,
        kAttrList2Float2
    );
}

void RenderManager::initRenderingSystems() {}

void RenderManager::printRenderInfo() {
    m_renderImpl->printInfo();
}

ivec2 RenderManager::calcOutputScaleByMode() {
    if (m_fitMode == FitMode::FIT) {
        return IRMath::max(
            ivec2(
                IRMath::min(
                    IRMath::floor(m_viewport.x / m_gameResolution.x),
                    IRMath::floor(m_viewport.y / m_gameResolution.y)
                )
            ),
            ivec2(1)
        );
    }
    if (m_fitMode == FitMode::STRETCH) {
        return IRMath::max(
            ivec2(
                IRMath::floor(m_viewport.x / m_gameResolution.x),
                IRMath::floor(m_viewport.y / m_gameResolution.y)
            ),
            ivec2(1)
        );
    }
    IR_ASSERT(false, "Unexpected FitMode type");
    return ivec2(1);
}

void RenderManager::updateOutputResolution() {
    m_outputScaleFactor = calcOutputScaleByMode();
    m_outputResolution = ivec2(
        m_gameResolution.x * m_outputScaleFactor.x,
        m_gameResolution.y * m_outputScaleFactor.y
    );
}

vec2 RenderManager::screenToOutputWindowOffset() const {
    return vec2(m_viewport.x - m_outputResolution.x, m_viewport.y - m_outputResolution.y) / vec2(2);
}

vec2 RenderManager::windowPointsToFramebufferPx(vec2 windowPoints) const {
    if (m_windowExtentPoints.x <= 0 || m_windowExtentPoints.y <= 0) {
        return vec2(0.0f);
    }
    return windowPoints * vec2(m_viewport) / vec2(m_windowExtentPoints);
}

vec2 RenderManager::framebufferPxToWindowPoints(vec2 framebufferPx) const {
    if (m_viewport.x <= 0 || m_viewport.y <= 0) {
        return vec2(0.0f);
    }
    return framebufferPx * vec2(m_windowExtentPoints) / vec2(m_viewport);
}

void RenderManager::resizeGuiCanvas(ivec2 newSize) {
    if (IREntity::getComponent<C_SizeTriangles>(m_guiCanvas).size_ == newSize)
        return;
    auto &textures = IREntity::getComponent<C_TriangleCanvasTextures>(m_guiCanvas);
    textures.onDestroy();
    textures = C_TriangleCanvasTextures{newSize};
    IREntity::getComponent<C_SizeTriangles>(m_guiCanvas).size_ = newSize;
    stampGuiCanvasSampleLayout();
}

void RenderManager::stampGuiCanvasSampleLayout() {
    IREntity::getComponent<C_TriangleCanvasTextures>(m_guiCanvas).renderedSampleLayout_ =
        m_guiFullResolution ? TrixelSampleLayout::RECTANGULAR : TrixelSampleLayout::LOCAL_TRIANGLES;
}

void RenderManager::setGuiScale(int scale) {
    scale = IRMath::clamp(scale, 1, 8);
    if (scale == m_guiScale)
        return;
    if (m_guiFullResolution)
        return; // full-resolution sizing overrides the scale divisor; don't record the intent
    m_guiScale = scale;

    ivec2 mainSize = IREntity::getComponent<C_SizeTriangles>(m_mainCanvas).size_;
    ivec2 newSize = mainSize / ivec2(scale);
    resizeGuiCanvas(newSize);
    IRE_LOG_INFO("GUI scale set to {}x (canvas {}x{})", scale, newSize.x, newSize.y);
}

int RenderManager::getGuiScale() const {
    return m_guiScale;
}

void RenderManager::setGuiCanvasFullResolution() {
    m_guiFullResolution = true;
    // The main framebuffer is sized gameResolution + buffer pixels; matching it
    // makes one GUI trixel == one framebuffer pixel (1:1, no iso stretch).
    const ivec2 fbSize = m_gameResolution + IRConstants::kSizeExtraPixelBuffer;
    resizeGuiCanvas(fbSize);
    stampGuiCanvasSampleLayout();
    IRE_LOG_INFO("GUI canvas set to full resolution ({}x{})", fbSize.x, fbSize.y);
}

void RenderManager::setHoveredTrixelVisible(bool visible) {
    m_hoveredTrixelVisible = visible;
}

bool RenderManager::isHoveredTrixelVisible() const {
    return m_hoveredTrixelVisible;
}

void RenderManager::setSunDirection(vec3 dir) {
    const float len = IRMath::length(dir);
    m_sunDirection = len > 0.0f ? dir / len : vec3(-0.3f, -0.2f, -0.93f);
}

vec3 RenderManager::getSunDirection() const {
    return m_sunDirection;
}

void RenderManager::setSunIntensity(float intensity) {
    m_sunIntensity = IRMath::max(0.0f, intensity);
}

float RenderManager::getSunIntensity() const {
    return m_sunIntensity;
}

void RenderManager::setSunAmbient(float ambient) {
    m_sunAmbient = IRMath::clamp(ambient, 0.0f, 1.0f);
}

float RenderManager::getSunAmbient() const {
    return m_sunAmbient;
}

void RenderManager::setSunShadowsEnabled(bool enabled) {
    m_sunShadowsEnabled = enabled;
}

bool RenderManager::getSunShadowsEnabled() const {
    return m_sunShadowsEnabled;
}

void RenderManager::setAOEnabled(bool enabled) {
    m_aoEnabled = enabled;
}

bool RenderManager::getAOEnabled() const {
    return m_aoEnabled;
}

void RenderManager::setVoxelOcclusionCullEnabled(bool enabled) {
    m_voxelOcclusionCullEnabled = enabled;
}

bool RenderManager::getVoxelOcclusionCullEnabled() const {
    return m_voxelOcclusionCullEnabled;
}

void RenderManager::setVoxelPerVoxelOcclusionEnabled(bool enabled) {
    m_voxelPerVoxelOcclusionEnabled = enabled;
}

bool RenderManager::getVoxelPerVoxelOcclusionEnabled() const {
    return m_voxelPerVoxelOcclusionEnabled;
}

void RenderManager::setDebugOverlay(DebugOverlayMode mode) {
    m_debugOverlayMode = mode;
}

DebugOverlayMode RenderManager::getDebugOverlay() const {
    return m_debugOverlayMode;
}

void RenderManager::setDepthColorDebug(bool on, float extent) {
    m_depthColorDebugOn = on;
    m_depthColorDebugExtent = extent;
}

bool RenderManager::getDepthColorDebugMode() const {
    return m_depthColorDebugOn;
}

float RenderManager::getDepthColorDebugExtent() const {
    return m_depthColorDebugExtent;
}

void RenderManager::setHDREnabled(bool enabled) {
    m_hdrEnabled = enabled;
}

bool RenderManager::getHDREnabled() const {
    return m_hdrEnabled;
}

void RenderManager::setExposure(float exposure) {
    m_hdrExposure = IRMath::max(0.0f, exposure);
}

float RenderManager::getExposure() const {
    return m_hdrExposure;
}

void RenderManager::setSkyIntensity(float intensity) {
    m_skyIntensity = IRMath::max(0.0f, intensity);
}

float RenderManager::getSkyIntensity() const {
    return m_skyIntensity;
}

void RenderManager::setSkyColor(vec3 color) {
    m_skyColor = color;
}

vec3 RenderManager::getSkyColor() const {
    return m_skyColor;
}

} // namespace IRRender
