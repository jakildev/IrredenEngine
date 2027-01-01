#ifndef SHAPE_DEBUG_SCENES_H
#define SHAPE_DEBUG_SCENES_H

#include "../shape_debug_state.hpp"

#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>

namespace IRShapeDebug {

// Quarter-voxel steps on a quarter-voxel raster lattice, while a sun-map texel
// spans about a voxel: a cast shadow that follows sub-voxel placement moves on
// every shot.
constexpr vec3 kMovingCasterStart{-2.0f, -2.0f, -4.0f};
constexpr vec3 kMovingCasterStep{0.0f, 0.0f, 0.25f};
constexpr int kMovingCasterSubdivisions = 2;
constexpr vec3 kMovingCasterSunDirection{0.5f, 0.7f, -0.5f};
constexpr const char *kNativeTextHiddenRun = "HIDDEN BEFORE";
constexpr int kNativeTextHiddenSizePx = 24;

void addNativeTextStrikeSample(int sizePx);

class SceneBuilder {
  public:
    explicit SceneBuilder(ShapeDebugState &state)
        : m_state(state) {}

    void tickVxsPlayback();
    void initRotationPickScene();
    void initSdfVoxelScene();
    void initMovingCasterScene();
    void initVoxelEntityCubeScene();
    void initNativeTextSampleScene();
    void initNativeTextFallbackScene();
    void initTextSizeSampleScene();
    void initVoxelTextSampleScene();
    void initCanvasImageSampleScene();
    void initFramebufferImageSampleScene();
    void initViewportPortraitScene();
    void initAoContactProbeScene();
    void initCullEvictTestScene();
    void initLodScene();
    void initLodZoomProfileScene();
    void initLodDenseSwapScene();
    void initLoadPrefabScene();
    void initPivotVerifyScene();
    void initZoomCalibrationScene();
    void initPivotFocusScene();
    void initGpuVoxelSmokeScene();
    void initDefaultScene();

    void initGlitchFixture();
    void initPostEffectsFixture();
    void initGlitchSubjectFixture();
    void queueCanvasImageSample();
    void queueFramebufferImageSample();

  private:
    void showVxsFrame(int index);
    void applyCheckerboard(IRComponents::C_VoxelSetNew &voxelSet, Color baseColor);
    vec3 hsvToRgbCpu(vec3 color);
    void applyDepthColor(
        IRComponents::C_VoxelSetNew &voxelSet, IRRender::ShapeType type, vec4 sdfParams
    );
    IREntity::EntityId createVoxelPoolShapeSized(
        vec3 position, IRRender::ShapeType type, vec4 shapeParams, Color color, ivec3 size
    );
    IREntity::EntityId createVoxelPoolShape(
        vec3 position, IRRender::ShapeType type, vec4 shapeParams, Color color, ivec3 halfExtent
    );
    IREntity::EntityId createCustomVoxelFigure(vec3 position, Color color);
    IREntity::EntityId
    createSDFShape(vec3 position, IRRender::ShapeType type, vec4 params, Color color);
    void createGpuVoxelTransformSmoke();
    void createSkinnedVoxelSmoke();
    bool spinShapeTypeFromName(const std::string &name, IRRender::ShapeType &out);
    void setupCanvasLighting();
    void buildCanvasImageSampleScene();
    void buildFramebufferImageSampleScene();
    void buildViewportPortraitScene();
    void queueImageRotationSample();
    void initGatherFilterFixture();

    ShapeDebugState &m_state;
};

} // namespace IRShapeDebug

#endif // SHAPE_DEBUG_SCENES_H
