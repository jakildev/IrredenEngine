#ifndef PERF_GRID_STATE_H
#define PERF_GRID_STATE_H

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/render/fog_of_war.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace PerfGridDemo {

enum class PerfGridMode {
    VoxelSet,
    Sdf,
    // Verification modes: allocate ONE `C_VoxelSetNew` of
    // size `grid_size`³ instead of per-cell entities, then drive the
    // active-slot mask either dense (all on) or hollow (sphere shell only).
    // Use these together to measure the visibility-compaction cost as a
    // function of active-voxel count while pool-occupancy stays constant.
    DenseSet,
    HollowSet,
    // Rotated-solidity validation gallery: a static scene of ISOLATED
    // multi-voxel entities (varied dimensions + an L-shape), one row at
    // integer positions and one at fractional offsets, plus minimal
    // touching / staircase-contact pairs. Nothing stacks, so every face
    // misdraw under yaw is attributable to a single entity or a single
    // two-entity contact — the reduction harness for the per-axis
    // face-alignment class.
    Gallery,
};

// Wave motion shape for the per-entity modes (voxel_set / sdf).
//   PerCell — the default: phase advances with (x+y+z), so a z-axis
//             oscillation travels through the volume as a visible wave.
//             Neighboring cells shear apart by up to 2·a·sin(π/λ) ≈
//             0.196·a (λ = 32 at grid_size 64), so amplitudes at or below
//             λ/(2π) ≈ 5.09 keep every adjacent rounded-cell step ≤ 1 and
//             the block stays watertight — the wave reads on the surface
//             without opening see-through slits. Larger amplitudes tear
//             transient gaps open (a deliberate scatter stress, not a bug).
//   Rigid   — every cell shares phase 0, so the grid glides as one block
//             along the screen-right iso axis (world (1,-1,0)). The
//             always-touching lattice is the solidity / occupancy-cull
//             reference. Per-entity update cost matches PerCell exactly
//             (each entity still ticks its own C_PeriodicIdle and
//             re-uploads its position every frame).
enum class WaveMode {
    Rigid,
    PerCell,
};

struct PerfGridSettings {
    PerfGridMode mode_ = PerfGridMode::VoxelSet;
    int gridSize_ = 64;
    // 1.0 = contiguous 1³ voxels → a solid grid_size³ block. Values > 1
    // open (spacing - 1) units of air between cells: at 2.0 the scene is a
    // 1/8-density lattice that reads as hollow under yaw and striped at
    // cardinals (configs/perf/sparse_lattice.lua keeps that scene).
    float spacing_ = 1.0f;
    WaveMode waveMode_ = WaveMode::PerCell;
    // 5.0 sits just under the per-cell tear threshold λ/(2π) ≈ 5.09 (see the
    // WaveMode note): the traveling wave stays fully visible while every
    // voxel remains on screen at every frame.
    float waveAmplitude_ = 5.0f;
    float wavePeriodSeconds_ = 4.0f;
    bool waveOffscreen_ = false;
    float initialZoom_ = 0.5f;
    float initialYaw_ = 0.0f;
    int fogStaggerPeriod_ = 1;
    int fogWindowPeriod_ = 1;
};

struct CliOverrides {
    bool modeSet_ = false;
    PerfGridMode mode_ = PerfGridMode::VoxelSet;
    bool gridSizeSet_ = false;
    int gridSize_ = 64;
    bool zoomSet_ = false;
    float zoom_ = 0.5f;
    bool yawSet_ = false;
    float yaw_ = 0.0f;
    float yawStep_ = 0.0f;
    bool pivotOrigin_ = false;
    bool defaultPivot_ = false;
    bool yawFirstFrameSet_ = false;
    float yawFirstFrame_ = 0.0f;
    int captureFrame_ = 0;
    bool yawRamp_ = false;
    bool yawRampCrops_ = false;
    bool yawRampWave_ = false;
    bool waveAmplitudeSet_ = false;
    float waveAmplitude_ = 0.0f;
    bool waveModeSet_ = false;
    WaveMode waveMode_ = WaveMode::PerCell;
    bool fogStaggerPeriodSet_ = false;
    int fogStaggerPeriod_ = 1;
    bool fogWindowPeriodSet_ = false;
    int fogWindowPeriod_ = 1;
    std::string configPreset_; // path from --config-preset, empty if absent
    // `--depth-probe X,Y`: per-frame composite-depth readback + log at
    // main-framebuffer texture pixel (X,Y), top-left origin (framebuffer-texture
    // space, not window/screenshot pixels). Off by default → no probe system
    // registered → flagless run byte-identical. Used to root-cause the
    // per-axis Y-over-X face-stripe depth crossing this demo exercises.
    bool depthProbeSet_ = false;
    IRMath::ivec2 depthProbePixel_{0, 0};
};

enum class FogLosFixture { NONE, ENABLED, DISABLED };

// Profile every frame in the window: update ticks and chunk-bound rebuilds
// make CPU costs bimodal, so the last inter-frame delta is not a useful mean.
struct AutoProfileStat {
    double sum_ = 0.0;
    double sumSquares_ = 0.0;
    unsigned int count_ = 0;

    void add(double ms) {
        sum_ += ms;
        sumSquares_ += ms * ms;
        ++count_;
    }

    double mean() const {
        return count_ == 0 ? 0.0 : sum_ / count_;
    }

    double stddev() const {
        if (count_ < 2) {
            return 0.0;
        }
        const double meanMs = mean();
        const double variance = (sumSquares_ / count_) - (meanMs * meanMs);
        return variance <= 0.0 ? 0.0 : IRMath::sqrt(static_cast<float>(variance));
    }
};

// The scopes the mean table reports, in the order the single-frame CPU line
// prints them.
constexpr const char *const kAutoProfileCpuScopes[] = {
    "voxelStage1", "voxelStage2", "voxelCompact", "input", "update", "render"
};
constexpr std::size_t kAutoProfileCpuScopeCount =
    sizeof(kAutoProfileCpuScopes) / sizeof(kAutoProfileCpuScopes[0]);

struct YawRampState {
    // The shots' label_ pointers point into labels_, which is filled once and
    // never grown, so the c_str() pointers stay valid.
    std::vector<IRVideo::AutoScreenshotShot> shots_;
    std::vector<std::string> labels_;
    IRVideo::RoiCrop centerCrop_{};
    int sweepFrames_ = 0;
};

struct AutoProfileState {
    int frames_ = 0;
    int count_ = 0;
    int warmupFrames_ = 0;
    AutoProfileStat frameTime_;
    AutoProfileStat cpu_[kAutoProfileCpuScopeCount];
    AutoProfileStat restamp_;
    std::uint32_t restampMax_ = 0;
    AutoProfileStat fogEvaluated_;
    std::uint32_t fogEvaluatedMax_ = 0;
};

struct RenderFlagsState {
    // Explicit enable pairs with --no-occlusion-cull for verification.
    bool occlusionCull_ = false;
    // --no-overlay: drop PERF_STATS_OVERLAY from the render
    // pipeline. The overlay bakes live CPU/GPU timing text into every frame, which
    // is run-variant and defeats a bit-identical screenshot compare. Off (overlay
    // present) by default; pass it to capture a deterministic frame, e.g. to prove
    // cull-on renders pixel-identical to cull-off on the heavily-occluded voxel_set
    // scene. The --auto-profile path enables frame timing explicitly, so timing
    // still works under --no-overlay.
    bool noOverlay_ = false;
    // --no-sun-shadows: disable sun shadows globally so the render cull
    // collapses from the shadow-feeder-widened extent back to the visible viewport
    // (`IRMath::shadowFeederIsoBounds` only widens when `getSunShadowsEnabled()`;
    // render/CLAUDE.md "Lighting culling invariants"). Pairs with --occlusion-cull
    // --auto-profile to measure the per-voxel cull's capture in the regime where the
    // WHOLE frustum is legally cullable — with shadows on, visibleVoxelCount is
    // dominated by off-screen shadow feeders the cull must not drop, so the ratio
    // understates the mechanism.
    bool noSunShadows_ = false;
    IRRender::DebugOverlayMode debugOverlay_ = IRRender::DebugOverlayMode::NONE;
    // Isolate the chunk cull for the per-voxel positive-fire gate.
    bool noPerVoxelOcclusion_ = false;
    // --feeder-classify-pad: a DIAGNOSTIC iso-texel pad on the shadow-feeder
    // classify box (`frameData_.visibleIsoBounds_`) and nothing else. It is the only
    // way to positive-fire stage 2's depth-only-feeder skip: at the shipped
    // +4-iso-px margin no on-screen pixel resolves from a feeder, so the skip is
    // invisible in every capture and a "byte-identical" result proves nothing.
    // A POSITIVE pad promotes off-screen feeders in the widened band to visibles
    // (the adequacy arm — must change no pixel); a NEGATIVE pad demotes on-screen
    // winners to feeders (the liveness arm — must change pixels, else the
    // instrument is vacuous). Shadow-neutral by construction at
    // `--subdivision-mode none`, where `feederSubCap == subdivisions == 1` makes a
    // voxel's stage-1 depth identical on either side of the classification, so only
    // stage 2's colour / entity-id tap can move. 0 (the default, and the flagless
    // path) is byte-identical to master. Driven by scripts/feeder-margin-verify.py.
    int feederClassifyPad_ = 0;
    bool feederClassifyPadSet_ = false;
};

// Static-resident fixtures (docs/design/static-residents.md, "Fixtures").
struct StaticFixtureState {
    // --wave-freeze: bake each per-cell wave's phase-0 offset into the
    // cell's spawn position instead of attaching C_PeriodicIdle. The wave-scene
    // geometry (WaveMode::PerCell's per-cell (x+y+z) phase gradient) is the only
    // content shape that produces (1,1,1)-coset voxel pairs the defect
    // needs; a live C_PeriodicIdle wave is not byte-identical run-to-run, so a
    // render-verify regression tier needs the frozen static twin instead. Off by
    // default -> flagless spawn path is untouched (byte-identical to master).
    bool waveFreeze_ = false;
    // A frozen cell (--wave-freeze, and not one of the moving cells) is created
    // with C_Static unless --no-static asks for the all-dynamic twin of the same
    // scene.
    bool noStatic_ = false;
    // --moving-fraction F: every round(1/F)-th cell by index stays dynamic and
    // carries the per-cell wave; zero keeps every cell frozen.
    int movingStride_ = 0;
    // --static-cycle: every kStaticCycleStride-th cell is thawed, raised two
    // cells and frozen again, keyed on the fixed-update count.
    bool staticCycle_ = false;
    // --recolor-every-update: every voxel set is recolored to its own color on
    // every fixed update, which bounds what the mutator route costs an entity
    // that is not static.
    bool recolorEveryUpdate_ = false;
    bool staticCells_ = false;
    bool staticFixture_ = false;
    bool staticBudgetLifted_ = false;
    bool staticWindowOpen_ = false;
    // Set when the fixture is ready; the next frame's first system opens the
    // profile window, so the window holds whole frames only.
    bool staticWindowOpening_ = false;
    int staticFixtureUpdates_ = 0;
    int staticFixtureFrames_ = 0;
    int staticFixtureExitCode_ = 0;
    std::vector<IREntity::EntityId> staticCycleCells_;
};

struct FogFixtureState {
    bool fogReveal_ = false;
    bool fogGhostHeavy_ = false;
    bool fogGhostSighting_ = false;
    bool fogGhostHeavyHide_ = false;
    FogLosFixture fogLos_ = FogLosFixture::NONE;
    bool fogLosUnexplored_ = false;
    int fogLosProbeFrame_ = 0;
    bool fogWorldPan_ = false;
    bool fogWorldPanPersist_ = false;
    bool fogTeleport_ = false;
    int fogWorldPanFrame_ = 0;
    int fogTeleportJumps_ = 0;
    IRPrefab::Fog::WorldFieldStats fogWorldPanTotals_{};
    IRPrefab::Fog::WorldFieldStats fogTeleportSinceJump_{};
    bool fogTier_ = false;
    int fogTierFrame_ = 0;
    bool fogRevealSweep_ = false;
    int fogSweepFrame_ = 0;
    bool fogRevealSurface_ = false;
    IRSystem::SystemId fogRevealEvalId_ = IRSystem::kNullSystemId;
};

// Every mutable object of the creation. The entry file holds the one instance.
struct PerfGridState {
    PerfGridSettings settings_{};
    CliOverrides cliOverrides_{};
    YawRampState yawRamp_;
    AutoProfileState autoProfile_;
    RenderFlagsState render_;
    StaticFixtureState staticFixture_;
    FogFixtureState fog_;
};

} // namespace PerfGridDemo

#endif /* PERF_GRID_STATE_H */
