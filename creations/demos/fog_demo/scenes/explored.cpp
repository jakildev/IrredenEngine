#include "scenes.hpp"

#include <irreden/ir_entity.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_profile.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/render/components/component_canvas_fog_of_war.hpp>
#include <irreden/render/components/component_entity_canvas.hpp>
#include <irreden/render/components/component_fog_field.hpp>
#include <irreden/render/components/component_fog_ghost.hpp>
#include <irreden/render/components/component_fog_revealed.hpp>
#include <irreden/render/components/component_per_axis_trixel_canvases.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/fog_of_war.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/voxel/components/component_shape_descriptor.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

using namespace IRComponents;
using IRMath::Color;
using IRMath::vec2;
using IRMath::vec3;
using IRMath::vec4;

namespace FogDemo {

// --explored-decay: the explored-state policy and per-cell channels over a
// persisted field. FIELD panels float above a floor at the origin and one at
// (2400, 0): explored memory on the default channel (decays), explored memory
// shielded on channel 2 (the policy mask never intersects it), a VISIBLE disc
// (never decays), and two source panels under the eighth (analytic) and
// ninth (field-tier) sources, each split into a half whose cells carry the
// sources' channel 2 and a half left on the default channel. The clock is the
// creation's: a render-front tick sets it from a per-shot table, so shot 1
// captures the memory before expiry, shot 2 the same pose one duration later,
// shot 3 the far panel (explored at t = 0, expired as its region reloads), shot
// 4 the return, and shot 5 a non-cardinal yaw over the source panels with a
// fog-hidden box outside the eighth disc's rim for the per-axis routes.
// Unexplored matter is painted the debug colour so the probe can count it.
constexpr std::uint64_t kExploredDecayDurationMs = 10000;
constexpr const char *kExploredDecaySaveRoot = "save_files/fog_explored_decay";
constexpr std::uint32_t kExploredDecayChannel = 1u << 1u;
// Raised panels isolate fog state from the floor; this is not a contact fixture.
constexpr float kExploredDecayPanelZ = 2.0f;
constexpr int kExploredDecayPanelHalf = 4;
constexpr int kExploredDecayDiscRadius = 6;
constexpr float kExploredDecaySourceRadius = 10.0f;
constexpr IRMath::ivec2 kExploredDecayMemoryCell{0, 40};
constexpr IRMath::ivec2 kExploredDecayShieldedCell{0, -40};
constexpr IRMath::ivec2 kExploredDecayVisibleCell{40, 0};
constexpr IRMath::ivec2 kExploredDecayEighthCell{-40, 20};
constexpr IRMath::ivec2 kExploredDecayNinthCell{-40, -20};
constexpr IRMath::ivec2 kExploredDecayFarCell{2400, 0};
constexpr IRMath::ivec2 kExploredDecayOverflowCell{-40, 34};
constexpr vec2 kExploredDecayFarIso{2400.0f, 2400.0f};
constexpr float kExploredDecayTiersYaw = 0.35f;
const IRVideo::AutoScreenshotShot kExploredDecayShots[] = {
    {2.0f, vec2(0, 0), 0.0f, "fog_explored_decay_before"},
    {2.0f, vec2(0, 0), 0.0f, "fog_explored_decay_after"},
    {2.0f, kExploredDecayFarIso, 0.0f, "fog_explored_decay_far"},
    {2.0f, vec2(0, 0), 0.0f, "fog_explored_decay_return"},
    {4.0f, vec2(0, 0), kExploredDecayTiersYaw, "fog_explored_decay_tiers_yaw"},
};
// The simulation clock each shot is captured at; the probe advances the clock
// to the next entry after capturing a shot.
constexpr std::uint64_t kExploredDecayShotClocks[] = {
    0,
    kExploredDecayDurationMs,
    kExploredDecayDurationMs,
    kExploredDecayDurationMs,
    kExploredDecayDurationMs,
};
static_assert(
    sizeof(kExploredDecayShotClocks) / sizeof(kExploredDecayShotClocks[0]) ==
        sizeof(kExploredDecayShots) / sizeof(kExploredDecayShots[0]),
    "one clock per explored-decay shot"
);

const IRVideo::AutoScreenshotShot kGhostPolicyShots[] = {
    {5.0f, vec2(12.0f, 0.0f), 0.0f, "fog_ghost_policy_held"},
    {7.0f, vec2(18.0f, 0.0f), 0.0f, "fog_ghost_policy_hide"},
    {5.0f, vec2(18.0f, 0.0f), 0.0f, "fog_ghost_policy_discarded"},
};

constexpr IRVideo::RoiCrop kCropsEntityReveal[] = {
    {1580, 240, 300, 680, "untagged_pillar"},
    {1260, 240, 300, 680, "governed_pillar"},
    {940, 240, 300, 680, "flagged_shape"},
    {620, 240, 300, 680, "unflagged_shape"},
    {260, 220, 360, 720, "governed_rim_pillar"},
    {2040, 240, 262, 700, "field_column"},
    {2295, 40, 265, 700, "exempt_pillar"},
};
const IRVideo::AutoScreenshotShot kEntityRevealShots[] = {
    {6.0f,
     vec2(0, 0),
     0.0f,
     "fog_entity_reveal",
     kCropsEntityReveal,
     sizeof(kCropsEntityReveal) / sizeof(kCropsEntityReveal[0])},
};
// Same framing and crops, own label: the soft-edge variant is a separate
// manifest run, so the hard-edge reference above never moves for it.
const IRVideo::AutoScreenshotShot kEntityRevealSoftShots[] = {
    {6.0f,
     vec2(0, 0),
     0.0f,
     "fog_entity_reveal_soft",
     kCropsEntityReveal,
     sizeof(kCropsEntityReveal) / sizeof(kCropsEntityReveal[0])},
};

namespace {

// BOX parameters are full sizes. The authored fog square conservatively covers
// this smaller SDF panel; it is not the voxel panel's geometric footprint.
IREntity::EntityId createExploredDecayPanel(IRMath::ivec2 centre, int sizeX, Color color) {
    return IREntity::createEntity(
        C_LocalTransform{
            vec3(static_cast<float>(centre.x), static_cast<float>(centre.y), kExploredDecayPanelZ)
        },
        C_ShapeDescriptor{
            IRRender::ShapeType::BOX,
            vec4(
                static_cast<float>(sizeX),
                static_cast<float>(kExploredDecayPanelHalf),
                1.0f,
                0.0f
            ),
            color
        },
        C_FogField{}
    );
}

// A voxel FIELD panel of `2 * halfX + 1` by `2 * kExploredDecayPanelHalf + 1`
// columns, two voxels thick, suspended above the floor. Voxel sets ride the
// cardinal, per-axis and overflow raster routes alike, which the source
// panels need for the rotated shot; their boundary faces recover positions in
// the neighbouring columns, so their probes compare counts, not exact totals.
IREntity::EntityId createExploredDecayVoxelPanel(IRMath::ivec2 centre, int halfX, Color color) {
    return IREntity::createEntity(
        C_LocalTransform{
            vec3(static_cast<float>(centre.x), static_cast<float>(centre.y), kExploredDecayPanelZ)
        },
        C_VoxelSetNew{
            IRMath::ivec3{2 * halfX + 1, 2 * kExploredDecayPanelHalf + 1, 2},
            color,
            true
        },
        C_FogField{}
    );
}

// Gives every cell of a panel's footprint the sources' channel, plus the
// column past each positive edge that a voxel panel's boundary faces recover.
void channelExploredDecayPanel(IRMath::ivec2 centre, int halfX, int positiveMargin) {
    for (int dy = -kExploredDecayPanelHalf; dy <= kExploredDecayPanelHalf + positiveMargin; ++dy) {
        for (int dx = -halfX; dx <= halfX + positiveMargin; ++dx) {
            IRPrefab::Fog::setCellChannels(centre.x + dx, centre.y + dy, kExploredDecayChannel);
        }
    }
}

// The source panels: a matching half (channel 2 cells) left of the source
// column and a disjoint half (default cells) right of it.
void createExploredDecaySourcePanels(
    IRMath::ivec2 source, IREntity::EntityId &match, IREntity::EntityId &disjoint
) {
    constexpr int kHalfWidth = 3;
    const IRMath::ivec2 matchCentre = source - IRMath::ivec2{kHalfWidth + 2, 0};
    const IRMath::ivec2 disjointCentre = source + IRMath::ivec2{kHalfWidth + 2, 0};
    match = createExploredDecayVoxelPanel(matchCentre, kHalfWidth, Color{90, 210, 120, 255});
    disjoint = createExploredDecayVoxelPanel(disjointCentre, kHalfWidth, Color{210, 110, 90, 255});
    channelExploredDecayPanel(matchCentre, kHalfWidth, 1);
}

struct ExploredDecayPanelCount {
    int texels_ = 0;
    int unexplored_ = 0;
};

ExploredDecayPanelCount countExploredDecayPanel(IREntity::EntityId entity) {
    ExploredDecayPanelCount count;
    const std::array entities{entity};
    countEntityTexels(entities, count.texels_, count.unexplored_);
    return count;
}

// The per-axis canvases' cells of @p entity and how many carry the debug
// colour, for the rotated shot the main canvas does not composite.
ExploredDecayPanelCount
countExploredDecayPerAxis(const C_PerAxisTrixelCanvases &axes, IREntity::EntityId entity) {
    ExploredDecayPanelCount count;
    const std::array entities{entity};
    std::vector<IREntity::EntityId> ids;
    std::vector<Color> colors;
    for (const auto &axis : axes.axes_) {
        axis.readEntityIds(axes.size_, ids);
        axis.readColors(axes.size_, colors);
        tallyEntityTexels(ids, colors, entities, count.texels_, count.unexplored_);
    }
    return count;
}

} // namespace

void driveExploredDecayClock(State &demo) {
    IRPrefab::Fog::setExploredTimeMs(demo.exploredDecay_.clockMs_);
}

void initExploredDecayScene(State &demo) {
    // The policy and root are initialization-only: they precede every cell
    // write, channel masks included.
    const bool policyAccepted = IRPrefab::Fog::setExploredPolicy(
        IRPrefab::Fog::ExploredPolicy::DECAY,
        kExploredDecayDurationMs
    );
    IR_ASSERT(policyAccepted, "the --explored-decay policy was refused");
    const bool rootAccepted = IRPrefab::Fog::setPersistenceRoot(kExploredDecaySaveRoot);
    IR_ASSERT(rootAccepted, "the --explored-decay persistence root was refused");
    IRPrefab::Fog::clear();
    IRPrefab::Fog::setExploredTimeMs(0);

    constexpr float kFloorZ = 5.0f;
    for (const IRMath::ivec2 centre : {IRMath::ivec2{0, 0}, kExploredDecayFarCell}) {
        IREntity::createEntity(
            C_LocalTransform{
                vec3(static_cast<float>(centre.x), static_cast<float>(centre.y), kFloorZ)
            },
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                vec4(96.0f, 96.0f, 2.0f, 0.0f),
                Color{150, 150, 160, 255}
            },
            C_FogField{}
        );
    }
    demo.exploredDecay_.memory_ = createExploredDecayPanel(
        kExploredDecayMemoryCell,
        kExploredDecayPanelHalf,
        Color{120, 180, 240, 255}
    );
    demo.exploredDecay_.shielded_ = createExploredDecayPanel(
        kExploredDecayShieldedCell,
        kExploredDecayPanelHalf,
        Color{240, 200, 110, 255}
    );
    demo.exploredDecay_.visible_ = createExploredDecayPanel(
        kExploredDecayVisibleCell,
        kExploredDecayPanelHalf,
        Color{230, 230, 230, 255}
    );
    demo.exploredDecay_.far_ = createExploredDecayPanel(
        kExploredDecayFarCell,
        kExploredDecayPanelHalf,
        Color{120, 180, 240, 255}
    );
    createExploredDecaySourcePanels(
        kExploredDecayEighthCell,
        demo.exploredDecay_.eighthMatch_,
        demo.exploredDecay_.eighthDisjoint_
    );
    createExploredDecaySourcePanels(
        kExploredDecayNinthCell,
        demo.exploredDecay_.ninthMatch_,
        demo.exploredDecay_.ninthDisjoint_
    );
    // Fog-hidden matter just outside the eighth disc's rim, inside the keep
    // ring, so the rotated shot's per-axis and overflow lanes paint it.
    demo.exploredDecay_.overflow_ = IREntity::createEntity(
        C_LocalTransform{vec3(
            static_cast<float>(kExploredDecayOverflowCell.x),
            static_cast<float>(kExploredDecayOverflowCell.y),
            2.0f
        )},
        C_VoxelSetNew{IRMath::ivec3{4, 4, 4}, Color{220, 180, 70, 255}, true},
        C_FogField{}
    );

    channelExploredDecayPanel(kExploredDecayShieldedCell, kExploredDecayPanelHalf, 0);
    IRPrefab::Fog::exploreRadius(
        kExploredDecayMemoryCell.x,
        kExploredDecayMemoryCell.y,
        kExploredDecayDiscRadius
    );
    IRPrefab::Fog::exploreRadius(
        kExploredDecayShieldedCell.x,
        kExploredDecayShieldedCell.y,
        kExploredDecayDiscRadius,
        kExploredDecayChannel
    );
    IRPrefab::Fog::revealRadius(
        kExploredDecayVisibleCell.x,
        kExploredDecayVisibleCell.y,
        kExploredDecayDiscRadius
    );
    IRPrefab::Fog::exploreRadius(
        kExploredDecayFarCell.x,
        kExploredDecayFarCell.y,
        kExploredDecayDiscRadius
    );

    // Seven analytic fillers far off-screen, then the eighth (analytic) and
    // ninth (field-tier) sources, all on channel 2.
    IRPrefab::Fog::clearVisionCircles();
    for (int i = 0; i < kMaxFogVisionCircles - 1; ++i) {
        IRPrefab::Fog::addVisionCircle(
            -1000.0f - static_cast<float>(i) * 10.0f,
            -1000.0f,
            1.0f,
            kFogVisionEdgeDefault,
            0.0f,
            0.0f,
            kFogVisionZCostMirrorUp,
            0.0f,
            kExploredDecayChannel
        );
    }
    const int eighth = IRPrefab::Fog::addVisionCircle(
        static_cast<float>(kExploredDecayEighthCell.x),
        static_cast<float>(kExploredDecayEighthCell.y),
        kExploredDecaySourceRadius,
        kFogVisionEdgeDefault,
        0.0f,
        0.0f,
        kFogVisionZCostMirrorUp,
        0.0f,
        kExploredDecayChannel
    );
    const int ninth = IRPrefab::Fog::addVisionCircle(
        static_cast<float>(kExploredDecayNinthCell.x),
        static_cast<float>(kExploredDecayNinthCell.y),
        kExploredDecaySourceRadius,
        kFogVisionEdgeDefault,
        0.0f,
        0.0f,
        kFogVisionZCostMirrorUp,
        0.0f,
        kExploredDecayChannel
    );
    IR_ASSERT(eighth == kMaxFogVisionCircles - 1 && ninth == -1, "the tier boundary moved");
}

void probeExploredDecay(State &demo, int shotIndex) {
    constexpr const char *kTag = "FOG-EXPLORED-DECAY";
    const auto &fog = IREntity::getComponent<C_CanvasFogOfWar>(IRRender::getActiveCanvasEntity());
    const IRPrefab::Fog::WorldFieldStats stats = IRPrefab::Fog::fieldStats();
    const char *label = kExploredDecayShots[shotIndex].label_;
    const bool rotated = shotIndex == 4;

    // Exact CPU and uploaded state of the memory and shielded centres.
    const std::uint8_t memoryState =
        IRPrefab::Fog::getCell(kExploredDecayMemoryCell.x, kExploredDecayMemoryCell.y);
    const std::uint8_t shieldedState =
        IRPrefab::Fog::getCell(kExploredDecayShieldedCell.x, kExploredDecayShieldedCell.y);
    const std::uint32_t shieldedChannels =
        IRPrefab::Fog::getCellChannels(kExploredDecayShieldedCell.x, kExploredDecayShieldedCell.y);
    const bool originShot = shotIndex != 2;
    if (originShot) {
        const std::optional<IRPrefab::Fog::FogWindowTexel> memoryTexel =
            IRPrefab::Fog::readWindowTexel(fog, kExploredDecayMemoryCell);
        const std::optional<IRPrefab::Fog::FogWindowTexel> shieldedTexel =
            IRPrefab::Fog::readWindowTexel(fog, kExploredDecayShieldedCell);
        requireFogProbe(
            kTag,
            memoryTexel.has_value() && memoryTexel->state_ == memoryState &&
                memoryTexel->channels_ == kFogChannelDefault,
            "the uploaded memory texel must carry the CPU state and the default mask"
        );
        requireFogProbe(
            kTag,
            shieldedTexel.has_value() && shieldedTexel->state_ == shieldedState &&
                shieldedTexel->channels_ == kExploredDecayChannel &&
                shieldedChannels == kExploredDecayChannel,
            "the uploaded shielded texel must carry the CPU state and channel 2"
        );
    }

    ExploredDecayPanelCount memory;
    ExploredDecayPanelCount shielded;
    ExploredDecayPanelCount visible;
    ExploredDecayPanelCount eighthMatch;
    ExploredDecayPanelCount eighthDisjoint;
    ExploredDecayPanelCount ninthMatch;
    ExploredDecayPanelCount ninthDisjoint;
    ExploredDecayPanelCount far;
    ExploredDecayPanelCount overflow;
    std::uint32_t overflowEntries = 0;
    if (rotated) {
        auto perAxis =
            IREntity::getComponentOptional<C_PerAxisTrixelCanvases>(IRRender::getCanvas("main"));
        requireFogProbe(
            kTag,
            perAxis.has_value() && perAxis.value()->isAllocated(),
            "the yaw shot must take the per-axis route"
        );
        const C_PerAxisTrixelCanvases &axes = *perAxis.value();
        eighthMatch = countExploredDecayPerAxis(axes, demo.exploredDecay_.eighthMatch_);
        eighthDisjoint = countExploredDecayPerAxis(axes, demo.exploredDecay_.eighthDisjoint_);
        ninthMatch = countExploredDecayPerAxis(axes, demo.exploredDecay_.ninthMatch_);
        ninthDisjoint = countExploredDecayPerAxis(axes, demo.exploredDecay_.ninthDisjoint_);
        overflow = countExploredDecayPerAxis(axes, demo.exploredDecay_.overflow_);
        overflowEntries = axes.settledOverflowCount_;
    } else {
        memory = countExploredDecayPanel(demo.exploredDecay_.memory_);
        shielded = countExploredDecayPanel(demo.exploredDecay_.shielded_);
        visible = countExploredDecayPanel(demo.exploredDecay_.visible_);
        eighthMatch = countExploredDecayPanel(demo.exploredDecay_.eighthMatch_);
        eighthDisjoint = countExploredDecayPanel(demo.exploredDecay_.eighthDisjoint_);
        ninthMatch = countExploredDecayPanel(demo.exploredDecay_.ninthMatch_);
        ninthDisjoint = countExploredDecayPanel(demo.exploredDecay_.ninthDisjoint_);
        far = countExploredDecayPanel(demo.exploredDecay_.far_);
    }
    IR_LOG_INFO(
        "{} shot={} clock={} expired={} loads={} evictions={} memoryState={} shieldedState={} "
        "memory={}/{} shielded={}/{} visible={}/{} eighthMatch={}/{} eighthDisjoint={}/{} "
        "ninthMatch={}/{} ninthDisjoint={}/{} far={}/{} overflowBox={}/{} overflowEntries={}",
        kTag,
        label,
        demo.exploredDecay_.clockMs_,
        stats.expired_,
        stats.loads_,
        stats.evictions_,
        memoryState,
        shieldedState,
        memory.unexplored_,
        memory.texels_,
        shielded.unexplored_,
        shielded.texels_,
        visible.unexplored_,
        visible.texels_,
        eighthMatch.unexplored_,
        eighthMatch.texels_,
        eighthDisjoint.unexplored_,
        eighthDisjoint.texels_,
        ninthMatch.unexplored_,
        ninthMatch.texels_,
        ninthDisjoint.unexplored_,
        ninthDisjoint.texels_,
        far.unexplored_,
        far.texels_,
        overflow.unexplored_,
        overflow.texels_,
        overflowEntries
    );

    // Source admission holds on every route the origin poses render: the
    // matching halves reveal (lit texels exist), the disjoint halves show no
    // lit texel — painted whole, or culled whole as unexplored matter outside
    // every analytic keep ring, which is the ninth source's half.
    const bool farShot = shotIndex == 2;
    if (!farShot) {
        requireFogProbe(
            kTag,
            eighthMatch.texels_ > 0 && eighthMatch.unexplored_ < eighthMatch.texels_,
            "eighth source must reveal its channel-2 half"
        );
        requireFogProbe(
            kTag,
            eighthDisjoint.texels_ > 0 && eighthDisjoint.unexplored_ == eighthDisjoint.texels_,
            "eighth source must not reveal a default cell"
        );
        requireFogProbe(
            kTag,
            ninthMatch.texels_ > 0 && ninthMatch.unexplored_ < ninthMatch.texels_,
            "ninth source must reveal its channel-2 half through the field tier"
        );
        requireFogProbe(
            kTag,
            ninthDisjoint.unexplored_ == ninthDisjoint.texels_,
            "ninth source must not reveal a default cell"
        );
    }
    if (rotated) {
        requireFogProbe(
            kTag,
            overflow.texels_ > 0 && overflow.unexplored_ == overflow.texels_,
            "the hidden box must be painted on the per-axis route"
        );
        requireFogProbe(
            kTag,
            overflowEntries > 0,
            "the rotated shot must exercise the overflow lane"
        );
    } else if (!farShot) {
        requireFogProbe(
            kTag,
            shielded.texels_ > 0 && shielded.unexplored_ == 0 && shieldedState == kFogStateExplored,
            "channel-2 memory never decays under the default policy mask"
        );
        requireFogProbe(
            kTag,
            visible.texels_ > 0 && visible.unexplored_ == 0,
            "a VISIBLE disc never decays"
        );
    }
    switch (shotIndex) {
    case 0:
        requireFogProbe(
            kTag,
            memory.texels_ > 0 && memory.unexplored_ == 0 && memoryState == kFogStateExplored,
            "memory must read explored before the deadline"
        );
        break;
    case 1:
        requireFogProbe(
            kTag,
            memory.texels_ > 0 && memory.unexplored_ == memory.texels_ &&
                memoryState == kFogStateUnexplored && stats.expired_ > 0,
            "memory must have expired whole at the deadline"
        );
        break;
    case 2:
        requireFogProbe(
            kTag,
            far.texels_ > 0 && far.unexplored_ == far.texels_ && stats.evictions_ > 0,
            "the far panel must read expired after the window moved"
        );
        break;
    case 3:
        requireFogProbe(
            kTag,
            memory.texels_ > 0 && memory.unexplored_ == memory.texels_ &&
                memoryState == kFogStateUnexplored,
            "returning must not resurrect expired memory"
        );
        break;
    default:
        break;
    }
    if (shotIndex + 1 <
        static_cast<int>(sizeof(kExploredDecayShotClocks) / sizeof(kExploredDecayShotClocks[0]))) {
        demo.exploredDecay_.clockMs_ = kExploredDecayShotClocks[shotIndex + 1];
    }
}

void snapshotBodyProbeBeforeFog(State &demo) {
    if (++demo.bodyProbe_.beforeFrame_ != demo.capture_.warmupFrames_ - 1) {
        return;
    }
    const auto &textures =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity());
    textures.readColorsSynced(demo.bodyProbe_.beforeColors_);
}

void probeEntityRevealBodies(State &demo) {
    if (++demo.bodyProbe_.frame_ != demo.capture_.warmupFrames_ ||
        demo.bodyProbe_.beforeColors_.empty()) {
        return;
    }
    const auto &textures =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity());
    std::vector<IRMath::uvec2> carriers;
    std::vector<Color> colors;
    std::vector<int> distances;
    textures.readEntityIdCarriers(carriers);
    textures.readColors(colors);
    textures.readDistances(distances);
    const auto *stage1 =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>(
            IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1)
        );
    const float zCeiling = kEdgeZCostObserverZ - kEdgeZCostCeilingFreeBand;

    for (const BodyProbeSubject &subject : demo.bodyProbe_.subjects_) {
        const IREntity::EntityId carrierEntity = subject.carrierEntity_ == IREntity::kNullEntity
                                                     ? subject.entity_
                                                     : subject.carrierEntity_;
        const auto revealed = IREntity::getComponentOptional<C_FogRevealed>(subject.entity_);
        int texels = 0;
        int aboveCeiling = 0;
        int cutFaceTexels = 0;
        int rated = 0;
        float ratioMin = 0.0f;
        float ratioMax = 0.0f;
        for (int y = 0; y < textures.size_.y; ++y) {
            for (int x = 0; x < textures.size_.x; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * textures.size_.x + x;
                if (!carrierIsEntity(carriers[i], carrierEntity)) {
                    continue;
                }
                ++texels;
                if ((carriers[i].y & IRRender::kEntityIdCutFaceMaskInHighWord) != 0u) {
                    ++cutFaceTexels;
                }
                const vec3 world =
                    canvasTexelToWorld(IRMath::ivec2(x, y), distances[i], stage1->frameData_);
                if (world.z < zCeiling) {
                    ++aboveCeiling;
                }
                const float before = luminanceOf(demo.bodyProbe_.beforeColors_[i]);
                if (before < kBodyProbeMinLuminance) {
                    continue;
                }
                const float ratio = luminanceOf(colors[i]) / before;
                ratioMin = rated == 0 ? ratio : IRMath::min(ratioMin, ratio);
                ratioMax = rated == 0 ? ratio : IRMath::max(ratioMax, ratio);
                ++rated;
            }
        }
        IR_LOG_INFO(
            "FOG-BODY-PROBE body={} factor={:.3f} shown={} texels={} aboveCeiling={} "
            "cutFaceTexels={} ratioMin={:.3f} ratioMax={:.3f}",
            subject.label_,
            revealed.has_value() ? (*revealed)->revealFactor_ : -1.0f,
            revealed.has_value() && (*revealed)->shown_,
            texels,
            aboveCeiling,
            cutFaceTexels,
            ratioMin,
            ratioMax
        );
    }
}

void probeGhostPolicy(State &demo, int shotIndex) {
    const auto &textures =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity());
    std::vector<IREntity::EntityId> ids;
    std::vector<Color> colors;
    textures.readEntityIds(ids);
    textures.readColors(colors);

    struct ProbeStats {
        int totalTexels = 0;
        int exploredTexels = 0;
    };
    const auto &subjects = demo.ghostPolicy_.probeSubjects_;
    std::vector<ProbeStats> stats(subjects.size());
    for (std::size_t pixel = 0; pixel < ids.size(); ++pixel) {
        // Last registration wins when two subjects share a carrier.
        const auto subject = std::find_if(
            subjects.rbegin(),
            subjects.rend(),
            [&](const GhostPolicyProbeSubject &candidate) {
                return candidate.carrierEntity_ == ids[pixel];
            }
        );
        if (subject == subjects.rend()) {
            continue;
        }
        ProbeStats &subjectStats = stats[static_cast<std::size_t>(subjects.rend() - subject) - 1u];
        ++subjectStats.totalTexels;
        const int minChannel = IRMath::min(
            static_cast<int>(colors[pixel].red_),
            IRMath::min(
                static_cast<int>(colors[pixel].green_),
                static_cast<int>(colors[pixel].blue_)
            )
        );
        const int maxChannel = IRMath::max(
            static_cast<int>(colors[pixel].red_),
            IRMath::max(
                static_cast<int>(colors[pixel].green_),
                static_cast<int>(colors[pixel].blue_)
            )
        );
        if (maxChannel - minChannel <= 12 && luminanceOf(colors[pixel]) >= 5.0f) {
            ++subjectStats.exploredTexels;
        }
    }

    const auto routeName = [](GhostPolicyRoute route) {
        switch (route) {
        case GhostPolicyRoute::RIGID:
            return "rigid";
        case GhostPolicyRoute::SKINNED:
            return "skinned";
        case GhostPolicyRoute::SHAPE:
            return "shape";
        case GhostPolicyRoute::CANVAS:
            return "canvas";
        }
        return "unknown";
    };
    for (std::size_t i = 0; i < demo.ghostPolicy_.probeSubjects_.size(); ++i) {
        const GhostPolicyProbeSubject &subject = demo.ghostPolicy_.probeSubjects_[i];
        const ProbeStats &subjectStats = stats[i];
        const auto &fog = IREntity::getComponent<C_FogRevealed>(subject.entity_);

        IR_LOG_INFO(
            "FOG-GHOST-PROBE shot={} route={} policy={} held={} total={} explored={}",
            shotIndex,
            routeName(subject.route_),
            subject.ghost_ ? "GHOST" : "HIDE",
            fog.ghostHeld_,
            subjectStats.totalTexels,
            subjectStats.exploredTexels
        );

        if (subject.route_ == GhostPolicyRoute::CANVAS) {
            const auto &canvas = IREntity::getComponent<C_EntityCanvas>(subject.entity_);
            const bool expectedVisible = shotIndex < 2 && subject.ghost_;
            requireFogProbe(
                "FOG-GHOST-PROBE",
                fog.ghostHeld_ == expectedVisible && canvas.fogGhost_ == expectedVisible &&
                    canvas.fogHidden_ != expectedVisible,
                "detached-canvas composite state did not match the hidden policy"
            );
            continue;
        }
        if (shotIndex < 2 && subject.ghost_) {
            const vec3 ghostPosition =
                IREntity::getComponent<C_FogGhost>(subject.entity_).pose_.translation_;
            const vec3 livePosition =
                IREntity::getComponent<C_WorldTransform>(subject.entity_).translation_;
            requireFogProbe(
                "FOG-GHOST-PROBE",
                fog.ghostHeld_ && subjectStats.totalTexels > 0 &&
                    subjectStats.exploredTexels == subjectStats.totalTexels &&
                    IRMath::length(ghostPosition - livePosition) > 20.0f,
                "GHOST route must draw explored matter while its live pose remains displaced"
            );
        } else {
            requireFogProbe(
                "FOG-GHOST-PROBE",
                !fog.ghostHeld_ && subjectStats.totalTexels == 0,
                shotIndex < 2 ? "HIDE route rendered after leaving visibility"
                              : "remembered-spot sighting did not discard the route"
            );
        }
    }

    if (shotIndex == 1) {
        IRPrefab::Fog::setVisionCircle(
            0.0f,
            0.0f,
            20.0f,
            kFogVisionEdgeDefault,
            kEdgeZCostObserverZ,
            0.0f,
            0.0f,
            0.0f
        );
    }
}

// One-shot picking probe for the fog whole-body carrier bit: after warmup,
// read the canvas entity-id channel decoded and raw, count the governed
// pillar's texels (decoded id match), how many carry the bit (raw), and how
// many whose raw carrier decodes to a different id than the decoded readback,
// then pick its topmost carrying texel — above the ceiling — through
// readEntityIdAt. Runs at the render front, so it reads the previous frame's
// completed ids.
void probeEntityRevealIds(State &demo) {
    if (++demo.entityReveal_.probeFrame_ != demo.capture_.warmupFrames_) {
        return;
    }
    const auto &textures =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity());
    std::vector<IREntity::EntityId> ids;
    std::vector<IRMath::uvec2> carriers;
    textures.readEntityIds(ids);
    textures.readEntityIdCarriers(carriers);

    const IREntity::EntityId expected = demo.entityReveal_.probe_;
    int texels = 0;
    int flagged = 0;
    int mismatched = 0;
    IRMath::ivec2 top{-1, -1};
    for (int y = 0; y < textures.size_.y; ++y) {
        for (int x = 0; x < textures.size_.x; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * textures.size_.x + x;
            if (ids[i] != expected) {
                continue;
            }
            ++texels;
            const IRMath::uvec2 raw = carriers[i];
            if (!carrierIsEntity(raw, expected)) {
                ++mismatched;
            }
            if ((raw.y & IRRender::kEntityIdFogWholeBodyMaskInHighWord) == 0u) {
                continue;
            }
            ++flagged;
            if (top.y < 0) {
                top = IRMath::ivec2(x, y);
            }
        }
    }
    const IREntity::EntityId read =
        top.y < 0 ? IREntity::kNullEntity : textures.readEntityIdAt(top);
    IR_LOG_INFO(
        "FOG-ID-PROBE expected={} read={} texel=({}, {}) texels={} flagged={} mismatched={}",
        demo.entityReveal_.probe_,
        read,
        top.x,
        top.y,
        texels,
        flagged,
        mismatched
    );
}

} // namespace FogDemo
