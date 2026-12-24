#ifdef FOG_DEMO_OCCLUSION_IMPLEMENTATION

constexpr float kOcclusionRadius = 12.0f;
constexpr float kOcclusionGroundZ = 4.5f;
constexpr float kOcclusionEyeHeight = 1.5f;
constexpr vec2 kOcclusionGroundObserver{-6.0f, 0.0f};
// Standing on the ridge's drawn top plane (-0.5), so the eye sits the same
// kOcclusionEyeHeight above it as the ground observer's eye does above the
// slab (that observer stands half a voxel into its top slab voxel, whose
// drawn top plane is 4).
constexpr vec3 kOcclusionRidgeObserver{0.0f, 0.0f, -0.5f};
constexpr vec3 kOcclusionRidgeCenter{0.0f, 0.0f, 1.0f};
constexpr IRMath::ivec3 kOcclusionRidgeSize{2, 16, 4};
constexpr vec3 kOcclusionBlockerCenter{0.5f, 0.5f, 1.5f};
constexpr vec4 kOcclusionBlockerSize{2.0f, 16.0f, 4.0f, 0.0f};
constexpr IRMath::ivec3 kOcclusionLongWallSize{2, 30, 4};
constexpr float kOcclusionTwoSourcesRadius = 10.0f;
constexpr vec2 kOcclusionSourceA{-6.0f, -6.0f};
constexpr vec2 kOcclusionSourceB{7.0f, 6.0f};
constexpr Color kOcclusionRidgeColor{200, 170, 120, 255};
constexpr Color kOcclusionBlockerColor{200, 120, 220, 255};

constexpr IRVideo::AutoScreenshotShot kOcclusionGroundShots[] = {
    {6.0f, vec2(0, 0), 0.0f, "fog_occlusion_ground"},
};
constexpr IRVideo::AutoScreenshotShot kOcclusionHighGroundShots[] = {
    {6.0f, vec2(0, 0), 0.0f, "fog_occlusion_high_ground"},
};
constexpr IRVideo::AutoScreenshotShot kOcclusionBlockerShots[] = {
    {6.0f, vec2(0, 0), 0.0f, "fog_occlusion_blocker"},
};
constexpr IRVideo::AutoScreenshotShot kOcclusionBlockerInertShots[] = {
    {6.0f, vec2(0, 0), 0.0f, "fog_occlusion_blocker_inert"},
};
constexpr IRVideo::AutoScreenshotShot kOcclusionTwoSourcesShots[] = {
    {5.0f, vec2(0, 0), 0.0f, "fog_occlusion_two_sources"},
};
constexpr IRVideo::AutoScreenshotShot kOcclusionFlatShots[] = {
    {6.0f, vec2(0, 0), 0.0f, "fog_occlusion_flat"},
};
constexpr IRVideo::AutoScreenshotShot kOcclusionGroundLosOffShots[] = {
    {6.0f, vec2(0, 0), 0.0f, "fog_occlusion_ground_los_off"},
};
// The high-ground pose under --los-softness, named apart from the hard row.
constexpr IRVideo::AutoScreenshotShot kOcclusionHighGroundSoftShots[] = {
    {6.0f, vec2(0, 0), 0.0f, "fog_occlusion_high_ground_soft"},
};

// --occlusion=column-top: the column-top reveal. Two FIELD voxel plateaus of
// equal height stand on the ground slab. A gated source on the main plateau's
// top reveals that top and, on its own, none of the walls under it (its
// march to a wall passes under the top plane). A gated source at the
// plateau's foot, capped by a hard ceiling part-way up the walls, reveals the
// two camera-facing walls up to that ceiling. The band of wall between the
// ceiling and the top is hidden from both sources, and is revealed only
// through the top: a column whose top a source reveals is known to its base.
// The control plateau stands inside the foot disc and outside the top
// source's, so no source reveals its top and its walls keep the cut above the
// foot source's ceiling. A change that removes fog-hidden matter above a
// ceiling must keep the main plateau's band: its column top is revealed.
// Both discs are soft-edged: a hard disc would tone a ceiling cut inside it
// with the radial rim cap instead of leaving it the unexplored colour.
constexpr IRMath::ivec3 kColumnTopPlateauSize{6, 6, 9};
// The lower XY corner of each plateau's drawn boxes. At yaw 0 the camera sees
// a plateau's X_NEG and Y_NEG walls, which lie on those two planes.
constexpr vec2 kColumnTopPlateauMin{-3.0f, -3.0f};
constexpr vec2 kColumnTopControlMin{-15.0f, 1.0f};
constexpr float kColumnTopGroundPlaneZ = 4.0f;
constexpr float kColumnTopTopPlaneZ =
    kColumnTopGroundPlaneZ - static_cast<float>(kColumnTopPlateauSize.z);
constexpr float kColumnTopEdge = 1.0f;
constexpr vec2 kColumnTopTopObserver{0.0f, 0.0f};
constexpr float kColumnTopTopRadius = 6.0f;
constexpr vec2 kColumnTopFootObserver{-8.0f, -8.0f};
constexpr float kColumnTopFootRadius = 20.0f;
constexpr float kColumnTopFootCeiling = 4.0f;
// The foot source's ceiling plane: wall matter above it (a smaller Z) is the
// band.
constexpr float kColumnTopCeilingPlaneZ = kColumnTopGroundPlaneZ - kColumnTopFootCeiling;
constexpr Color kColumnTopPlateauColor{225, 180, 95, 255};
constexpr Color kColumnTopControlColor{120, 200, 215, 255};
constexpr float kColumnTopShotYaw = 0.35f;
constexpr IRVideo::AutoScreenshotShot kOcclusionColumnTopShots[] = {
    {8.0f, vec2(0, 0), 0.0f, "fog_occlusion_column_top"},
    {8.0f, vec2(0, 0), kColumnTopShotYaw, "fog_occlusion_column_top_yaw"},
};

constexpr float columnTopSquaredDistance(vec2 a, vec2 b) {
    return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
}
constexpr float columnTopSquared(float value) {
    return value * value;
}
constexpr vec2 kColumnTopPlateauExtent{
    static_cast<float>(kColumnTopPlateauSize.x), static_cast<float>(kColumnTopPlateauSize.y)
};
static_assert(
    kColumnTopCeilingPlaneZ > kColumnTopTopPlaneZ &&
        kColumnTopCeilingPlaneZ < kColumnTopGroundPlaneZ,
    "the foot source's ceiling must cut the plateau walls part-way up"
);
static_assert(
    columnTopSquaredDistance(
        kColumnTopTopObserver, kColumnTopPlateauMin + kColumnTopPlateauExtent
    ) < columnTopSquared(kColumnTopTopRadius - kColumnTopEdge) &&
        columnTopSquaredDistance(kColumnTopTopObserver, kColumnTopPlateauMin) <
            columnTopSquared(kColumnTopTopRadius - kColumnTopEdge),
    "the top source must reveal the main plateau's whole top at full strength"
);
static_assert(
    columnTopSquaredDistance(
        kColumnTopTopObserver,
        vec2(kColumnTopControlMin.x + kColumnTopPlateauExtent.x, kColumnTopControlMin.y)
    ) > columnTopSquared(kColumnTopTopRadius + kColumnTopEdge),
    "the control plateau's nearest corner must lie outside the top source's disc"
);
static_assert(
    columnTopSquaredDistance(
        kColumnTopFootObserver,
        vec2(kColumnTopPlateauMin.x, kColumnTopPlateauMin.y + kColumnTopPlateauExtent.y)
    ) < columnTopSquared(kColumnTopFootRadius - kColumnTopEdge) &&
        columnTopSquaredDistance(
            kColumnTopFootObserver,
            vec2(kColumnTopControlMin.x, kColumnTopControlMin.y + kColumnTopPlateauExtent.y)
        ) < columnTopSquared(kColumnTopFootRadius - kColumnTopEdge),
    "the foot source must reach both plateaus' camera-facing walls at full strength"
);
static_assert(
    kColumnTopFootObserver.x < kColumnTopPlateauMin.x &&
        kColumnTopFootObserver.y < kColumnTopPlateauMin.y,
    "the foot source must stand in front of both camera-facing walls of the main plateau"
);

constexpr IRMath::ivec3 kOcclusionNearProbe{-3, 0, 4};
constexpr IRMath::ivec3 kOcclusionFarProbe{6, 0, 4};

void probeOcclusionLineOfSight() {
    if (++g_fogDemo.occlusion_.probeFrame_ != g_fogDemo.capture_.warmupFrames_) {
        return;
    }
    const vec3 eye(kOcclusionGroundObserver, kOcclusionGroundZ - kOcclusionEyeHeight);
    IR_LOG_INFO(
        "FOG-LOS-PROBE near={} far={}",
        IRPrefab::Fog::lineOfSight(eye, vec3(kOcclusionNearProbe)) ? 1 : 0,
        IRPrefab::Fog::lineOfSight(eye, vec3(kOcclusionFarProbe)) ? 1 : 0
    );
}

// The high-ground scene's authored geometry, read by the hole oracle below
// instead of the published column field. A voxel box of `size` centred on
// `centre` places its voxels at centre - (size - 1) / 2 through
// centre + (size - 1) / 2; the raster snaps each position onto its subdivision
// lattice and fills the unit cube on that corner, and a column's top plane is
// its lowest snapped z (+Z is down). The slab is three voxels deep, centred
// on z 5 (createEdgeGroundSlab).
constexpr float kOcclusionSlabTopVoxelZ = 4.0f;

struct OcclusionRidgeBounds {
    vec2 min_;
    vec2 max_;
    float topZ_;
};

// The ridge's drawn footprint and top plane at raster subdivision @p scale.
OcclusionRidgeBounds snappedOcclusionRidge(int scale) {
    const auto snap = [scale](float position) {
        return static_cast<float>(IRMath::roundHalfUp(position * static_cast<float>(scale))) /
               static_cast<float>(scale);
    };
    const vec3 halfSpan = 0.5f * (vec3(kOcclusionRidgeSize) - vec3(1.0f));
    const vec3 low = kOcclusionRidgeCenter - halfSpan;
    const vec3 high = kOcclusionRidgeCenter + halfSpan;
    return OcclusionRidgeBounds{
        vec2(snap(low.x), snap(low.y)),
        vec2(snap(high.x) + 1.0f, snap(high.y) + 1.0f),
        snap(low.z)
    };
}

// The clearance the high-ground eye's segment keeps over @p ridge on its way
// to the slab-top point @p target. The eye stands inside the ridge footprint
// and the segment descends to the target, so its lowest point over the ridge
// is where it leaves the footprint, and the ridge is the only column whose top
// lies above the target: that one exit is both the gate's hard clearance and
// the band clearance the softness grades. The target is the slab's top plane
// stepped kFogLosFaceBias up its normal, as the pass's canonical sample is.
float authoredHighGroundClearance(const OcclusionRidgeBounds &ridge, vec2 target) {
    const vec3 eye(vec2(kOcclusionRidgeObserver), kOcclusionRidgeObserver.z - kOcclusionEyeHeight);
    const vec2 delta = target - vec2(eye);
    float tExit = std::numeric_limits<float>::infinity();
    for (int axis = 0; axis < 2; ++axis) {
        if (delta[axis] != 0.0f) {
            const float wall = delta[axis] > 0.0f ? ridge.max_[axis] : ridge.min_[axis];
            tExit = IRMath::min(tExit, (wall - eye[axis]) / delta[axis]);
        }
    }
    const float targetZ = kOcclusionSlabTopVoxelZ - IRPrefab::Fog::kFogLosFaceBias;
    return ridge.topZ_ - (eye.z + tExit * (targetZ - eye.z));
}

// The reveal and cut policies the hole oracle grades the readback under: the
// authored one, and four corruptions of a single decision the readback must
// reject. LOS_IGNORED drops the gate, HARD_LOS drops its softness,
// ADMISSION_INVERTED flips the dissolve test, and KEY_SHIFTED keys the
// dissolve on the neighbouring voxel.
enum class HoleOraclePolicy {
    AUTHORED,
    LOS_IGNORED,
    HARD_LOS,
    ADMISSION_INVERTED,
    KEY_SHIFTED,
};
constexpr std::array<std::pair<HoleOraclePolicy, const char *>, 5> kHoleOraclePolicies{{
    {HoleOraclePolicy::AUTHORED, "authored"},
    {HoleOraclePolicy::LOS_IGNORED, "losIgnored"},
    {HoleOraclePolicy::HARD_LOS, "hardLos"},
    {HoleOraclePolicy::ADMISSION_INVERTED, "admissionInverted"},
    {HoleOraclePolicy::KEY_SHIFTED, "keyShifted"},
}};
// A texel grades only where its verdict cannot turn on rounding: its
// clearance clear of the gate's two knees and its dissolve key clear of the
// admission threshold. A retained texel's state must also stay far enough
// from zero that its colour cannot read as unexplored.
constexpr float kHoleOracleClearanceMargin = 0.05f;
constexpr float kHoleOracleHashMargin = 0.01f;
constexpr float kHoleOracleMinRetainedState = 0.1f;
// A texel recovered on a half-integer plane lies on the seam between two
// dissolve keys, and the pass's rounding of its own recovery may land it on
// either; it must match the verdict under one of the two.
constexpr float kHoleOracleSeamEpsilon = 1.0e-3f;
// Each corrupted policy must miss at least this share of the graded band.
constexpr int kHoleOracleCorruptionShareDivisor = 8;

// The gate's factor from an authored clearance, written out rather than taken
// from losVisibilityFromClearance so the oracle shares no code with the
// engine's line-of-sight path.
float holeOracleVisibility(float clearance, float softness) {
    return clearance < -IRComponents::kFogLosClearanceTolerance
               ? 0.0f
               : IRMath::smoothstep(0.0f, softness, clearance);
}

// Whether @p policy paints a slab-top texel the unexplored colour, given its
// authored clearance and dissolve key.
bool holeOracleHidden(
    HoleOraclePolicy policy, float clearance, IRMath::ivec3 key, float softness, float density
) {
    if (policy == HoleOraclePolicy::LOS_IGNORED) {
        return false;
    }
    const float visibility = holeOracleVisibility(clearance, softness);
    if (visibility <= 0.0f) {
        return true;
    }
    if (policy == HoleOraclePolicy::HARD_LOS || visibility >= 1.0f) {
        return false;
    }
    const IRMath::ivec3 hashed =
        policy == HoleOraclePolicy::KEY_SHIFTED ? key + IRMath::ivec3(1, 0, 0) : key;
    const bool dissolved =
        IRPrefab::Fog::detail::revealSurfaceHash01(hashed) > IRMath::mix(1.0f, visibility, density);
    return policy == HoleOraclePolicy::ADMISSION_INVERTED ? !dissolved : dissolved;
}

// The texels of one dissolve key on the slab top: how many the readback
// paints unexplored and how many the authored policy dissolves.
struct HoleOracleCell {
    int texels_ = 0;
    int hidden_ = 0;
    int dissolved_ = 0;
    float clearance_ = 0.0f;
};

int holeProbeCaptureFrame() {
    return g_fogDemo.capture_.warmupFrames_ + 1 + g_fogDemo.capture_.settleFrames_;
}

// Render front: the frame ahead of the capture renders untreated, and the
// capture frame restores the treatment after reading that frame back.
void driveOcclusionHoleControl() {
    ++g_fogDemo.holeProbe_.frame_;
    if (g_fogDemo.holeProbe_.frame_ == holeProbeCaptureFrame() - 1) {
        IRPrefab::Fog::clearRevealSurfaceTreatment();
    } else if (g_fogDemo.holeProbe_.frame_ == holeProbeCaptureFrame()) {
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity())
            .readColors(g_fogDemo.holeProbe_.controlColors_);
        IRPrefab::Fog::setRevealSurfaceTreatment(kRevealTreatmentDensity, kRevealTreatmentTone);
    }
}

void snapshotOcclusionHoleBefore() {
    if (g_fogDemo.holeProbe_.frame_ == holeProbeCaptureFrame()) {
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity())
            .readColorsSynced(g_fogDemo.holeProbe_.beforeColors_);
    }
}

// The black holes in the high-ground soft band, graded on the capture frame
// against the authored geometry rather than the published column field:
// every slab-top texel well inside the hard disc is classified by the ridge
// clearance of its own segment and its dissolve key. The authored policy must
// reproduce the readback on every graded texel and each corrupted policy must
// miss a share of the band. The treatment-off control keeps every texel the
// treatment dissolves, so the holes are exactly the treated difference, and
// the lit composite under each hole is the slab's own: the geometry, depth
// winner and lighting are intact before the fog pass paints it.
void probeOcclusionHoles(int) {
    const auto canvas = IRRender::getActiveCanvasEntity();
    const auto &textures = IREntity::getComponent<C_TriangleCanvasTextures>(canvas);
    const auto &fog = IREntity::getComponent<C_CanvasFogOfWar>(canvas);
    std::vector<IREntity::EntityId> ids;
    std::vector<Color> colors;
    std::vector<int> distances;
    textures.readEntityIds(ids);
    textures.readColorsSynced(colors);
    textures.readDistances(distances);
    requireSurfaceProbe(
        g_fogDemo.holeProbe_.frame_ == holeProbeCaptureFrame() &&
            g_fogDemo.holeProbe_.controlColors_.size() == colors.size() &&
            g_fogDemo.holeProbe_.beforeColors_.size() == colors.size(),
        "the hole oracle's controls were not taken at the capture pose"
    );
    const auto &frameData =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>(
            IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1)
        )
            ->frameData_;
    const int scale = rasterScale(frameData);
    const OcclusionRidgeBounds ridge = snappedOcclusionRidge(scale);
    const vec3 unexplored(fog.observers_.unexploredColor_);
    const vec2 centre(kOcclusionRidgeObserver);
    const IREntity::EntityId slab = g_fogDemo.occlusion_.slab_;
    const float softness = g_fogDemo.occlusion_.losSoftness_;
    const float density = fog.observers_.dissolveDensity();
    const float gradedRadius = kOcclusionRadius - 1.0f;

    int slabTop = 0;
    int graded = 0;
    int gradedBand = 0;
    int seamTexels = 0;
    int seamMisses = 0;
    std::array<int, kHoleOraclePolicies.size()> misses{};
    int treatedHoles = 0;
    int holesOutsideDissolve = 0;
    int controlRemoved = 0;
    int holesUnlitBefore = 0;
    float expectedHoles = 0.0f;
    int bandTexels = 0;
    std::map<std::array<int, 3>, HoleOracleCell> cells;
    for (int y = 0; y < textures.size_.y; ++y) {
        for (int x = 0; x < textures.size_.x; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * textures.size_.x + x;
            if (ids[i] != slab) {
                continue;
            }
            const vec3 world = canvasTexelToWorld(IRMath::ivec2(x, y), distances[i], frameData);
            if (IRMath::length(vec2(world) - centre) > gradedRadius ||
                IRMath::abs(world.z - kOcclusionSlabTopVoxelZ) >= 0.5f) {
                continue;
            }
            ++slabTop;
            const float clearance = authoredHighGroundClearance(ridge, vec2(world));
            const float visibility = holeOracleVisibility(clearance, softness);
            const bool inBand = visibility > 0.0f && visibility < 1.0f;
            const float keep = IRMath::mix(1.0f, visibility, density);
            const IRMath::ivec3 key = IRMath::roundVec3HalfUp(world);
            const IRMath::ivec3 low = IRMath::roundVec3HalfUp(
                world - vec3(kHoleOracleSeamEpsilon, kHoleOracleSeamEpsilon, 0.0f)
            );
            const bool seam = low != key;
            const std::array<IRMath::ivec3, 4> seamKeys{
                key,
                IRMath::ivec3(low.x, key.y, key.z),
                IRMath::ivec3(key.x, low.y, key.z),
                low
            };
            const bool hidden = colorMatches(colors[i], unexplored);
            const bool controlHidden =
                colorMatches(g_fogDemo.holeProbe_.controlColors_[i], unexplored);
            const auto hiddenUnder = [&](HoleOraclePolicy policy, IRMath::ivec3 at) {
                return holeOracleHidden(policy, clearance, at, softness, density);
            };
            const auto anyKey = [&](auto &&test) {
                return std::any_of(seamKeys.begin(), seamKeys.end(), test);
            };
            const bool dissolved = inBand && anyKey([&](IRMath::ivec3 at) {
                                       return hiddenUnder(HoleOraclePolicy::AUTHORED, at);
                                   });

            HoleOracleCell &cell = cells[{key.x, key.y, key.z}];
            ++cell.texels_;
            cell.hidden_ += hidden ? 1 : 0;
            cell.dissolved_ += dissolved ? 1 : 0;
            cell.clearance_ = clearance;
            if (hidden && !controlHidden) {
                ++treatedHoles;
                holesOutsideDissolve += dissolved ? 0 : 1;
                holesUnlitBefore +=
                    colorMatches(g_fogDemo.holeProbe_.beforeColors_[i], unexplored) ? 1 : 0;
            }
            if (controlHidden && visibility >= kHoleOracleMinRetainedState) {
                ++controlRemoved;
            }
            if (inBand) {
                ++bandTexels;
                expectedHoles += 1.0f - keep;
            }

            const auto hashDecisive = [&](IRMath::ivec3 at) {
                return IRMath::abs(IRPrefab::Fog::detail::revealSurfaceHash01(at) - keep) >
                       kHoleOracleHashMargin;
            };
            const bool decisive =
                IRMath::abs(clearance) > kHoleOracleClearanceMargin &&
                IRMath::abs(clearance - softness) > kHoleOracleClearanceMargin &&
                (!inBand || std::all_of(seamKeys.begin(), seamKeys.end(), hashDecisive)) &&
                (visibility <= 0.0f || dissolved || visibility >= kHoleOracleMinRetainedState);
            if (!decisive) {
                continue;
            }
            if (seam) {
                ++seamTexels;
                seamMisses += anyKey([&](IRMath::ivec3 at) {
                    return hiddenUnder(HoleOraclePolicy::AUTHORED, at) == hidden;
                })
                                  ? 0
                                  : 1;
                continue;
            }
            ++graded;
            gradedBand += inBand ? 1 : 0;
            for (std::size_t p = 0; p < kHoleOraclePolicies.size(); ++p) {
                misses[p] += hiddenUnder(kHoleOraclePolicies[p].first, key) != hidden ? 1 : 0;
            }
        }
    }

    // A whole hole key beside a whole retained band key, both clear of the
    // admission threshold: the selected samples.
    const auto clearOfThreshold = [&](const std::array<int, 3> &at, const HoleOracleCell &of) {
        const float keep =
            IRMath::mix(1.0f, holeOracleVisibility(of.clearance_, softness), density);
        return IRMath::abs(
                   IRPrefab::Fog::detail::revealSurfaceHash01(IRMath::ivec3(at[0], at[1], at[2])) -
                   keep
               ) > kHoleOracleHashMargin;
    };
    int holeKeys = 0;
    int selected = 0;
    for (const auto &[key, cell] : cells) {
        if (cell.dissolved_ != cell.texels_ || cell.hidden_ != cell.texels_) {
            continue;
        }
        ++holeKeys;
        if (selected >= 3 || !clearOfThreshold(key, cell)) {
            continue;
        }
        for (const IRMath::ivec2 step :
             {IRMath::ivec2(1, 0),
              IRMath::ivec2(-1, 0),
              IRMath::ivec2(0, 1),
              IRMath::ivec2(0, -1)}) {
            const auto kept = cells.find({key[0] + step.x, key[1] + step.y, key[2]});
            if (kept == cells.end() || kept->second.hidden_ != 0 ||
                kept->second.clearance_ <= 0.0f || kept->second.clearance_ >= softness ||
                !clearOfThreshold(kept->first, kept->second)) {
                continue;
            }
            const auto describe = [&](const std::array<int, 3> &at, const HoleOracleCell &of) {
                const IRMath::ivec3 voxel(at[0], at[1], at[2]);
                return fmt::format(
                    "({},{},{}) clearance={:.3f} hash={:.3f} keep<={:.3f}",
                    voxel.x,
                    voxel.y,
                    voxel.z,
                    of.clearance_,
                    IRPrefab::Fog::detail::revealSurfaceHash01(voxel),
                    IRMath::mix(1.0f, holeOracleVisibility(of.clearance_, softness), density)
                );
            };
            IR_LOG_INFO(
                "FOG-HOLE-ORACLE hole={} kept={}",
                describe(key, cell),
                describe(kept->first, kept->second)
            );
            ++selected;
            break;
        }
    }

    IR_LOG_INFO(
        "FOG-HOLE-ORACLE scale={} ridge=x[{},{}] y[{},{}] top={} slabTop={} band={} "
        "expectedHoles={:.1f} treatedHoles={} holeKeys={} graded={} gradedBand={} seam={} "
        "seamMisses={} holesOutsideDissolve={} controlRemoved={} holesUnlitBefore={}",
        scale,
        ridge.min_.x,
        ridge.max_.x,
        ridge.min_.y,
        ridge.max_.y,
        ridge.topZ_,
        slabTop,
        bandTexels,
        expectedHoles,
        treatedHoles,
        holeKeys,
        graded,
        gradedBand,
        seamTexels,
        seamMisses,
        holesOutsideDissolve,
        controlRemoved,
        holesUnlitBefore
    );
    for (std::size_t p = 0; p < kHoleOraclePolicies.size(); ++p) {
        IR_LOG_INFO(
            "FOG-HOLE-ORACLE policy={} misses={}",
            kHoleOraclePolicies[p].second,
            misses[p]
        );
    }
    requireSurfaceProbe(gradedBand > 0, "the hole oracle graded no band texel");
    requireSurfaceProbe(
        misses[0] == 0 && seamMisses == 0,
        "the readback disagrees with the authored reveal and cut policy"
    );
    requireSurfaceProbe(selected > 0, "no hole key has a retained band neighbour");
    for (std::size_t p = 1; p < kHoleOraclePolicies.size(); ++p) {
        requireSurfaceProbe(
            misses[p] * kHoleOracleCorruptionShareDivisor >= gradedBand,
            "a corrupted policy is indistinguishable from the readback"
        );
    }
    requireSurfaceProbe(
        treatedHoles > 0 && holesOutsideDissolve == 0,
        "a treated hole lies outside the authored dissolve"
    );
    requireSurfaceProbe(controlRemoved == 0, "the treatment-off control removed visible floor");
    requireSurfaceProbe(
        holesUnlitBefore == 0,
        "a hole's lit composite was already unexplored before the fog pass"
    );
}

// The soft line-of-sight band of --occlusion=high-ground --los-softness under
// --reveal-treatment: every band texel lies on the slab's top face inside the
// hard disc, so the untreated prediction carries the hard-disc rim lift and
// no cap. The dissolve is graded against the oracle's own hash decision per
// texel, and the band must stay a thin strip of the slab.
void probeOcclusionSurface() {
    if (++g_fogDemo.surfaceProbe_.frame_ != g_fogDemo.capture_.warmupFrames_ ||
        g_fogDemo.bodyProbe_.beforeColors_.empty()) {
        return;
    }
    const auto &textures =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity());
    const auto &fog = IREntity::getComponent<C_CanvasFogOfWar>(IRRender::getActiveCanvasEntity());
    std::vector<IREntity::EntityId> ids;
    std::vector<Color> colors;
    std::vector<int> distances;
    textures.readEntityIds(ids);
    textures.readColors(colors);
    textures.readDistances(distances);
    const auto *stage1 =
        IRSystem::getSystemParams<IRSystem::System<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>>(
            IRSystem::findSystem(IRSystem::VOXEL_TO_TRIXEL_STAGE_1)
        );
    const vec3 unexplored(fog.observers_.unexploredColor_);
    const vec2 centre(kOcclusionRidgeObserver);
    const IREntity::EntityId expected = g_fogDemo.occlusion_.slab_;

    int slabTexels = 0;
    int hidden = 0;
    int lit = 0;
    int gpuPartial = 0;
    int partialBand = 0;
    int dissolved = 0;
    int retained = 0;
    int capToned = 0;
    int disagreements = 0;
    IRMath::ivec2 bandMin(textures.size_);
    IRMath::ivec2 bandMax(-1);
    for (int y = 0; y < textures.size_.y; ++y) {
        for (int x = 0; x < textures.size_.x; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * textures.size_.x + x;
            if (ids[i] != expected) {
                continue;
            }
            ++slabTexels;
            const Color before = g_fogDemo.bodyProbe_.beforeColors_[i];
            const bool gpuHidden = colorMatches(colors[i], unexplored);
            const bool gpuLit = colorEquals(colors[i], before);
            gpuPartial += !gpuHidden && !gpuLit ? 1 : 0;
            const vec3 world =
                canvasTexelToWorld(IRMath::ivec2(x, y), distances[i], stage1->frameData_);
            // The band is where line of sight alone grades a radially full sample.
            const float radial = IRPrefab::Fog::evalVisionReveal(fog.observers_, world);
            const float plain = IRPrefab::Fog::evalReveal(fog, world);
            hidden += plain <= 0.0f ? 1 : 0;
            lit += plain >= 1.0f ? 1 : 0;
            if (radial < 1.0f || plain <= 0.0f || plain >= 1.0f) {
                continue;
            }
            ++partialBand;
            bandMin = IRMath::min(bandMin, IRMath::ivec2(x, y));
            bandMax = IRMath::max(bandMax, IRMath::ivec2(x, y));
            const IRPrefab::Fog::RevealSurfaceSample treated =
                IRPrefab::Fog::evalRevealSurface(fog, world);
            if (treated.state_ <= 0.0f) {
                ++dissolved;
                disagreements += gpuHidden ? 0 : 1;
                continue;
            }
            ++retained;
            disagreements += gpuHidden ? 1 : 0;
            const vec3 source(IRMath::colorToVec4(before));
            const float distPastRim = IRMath::length(vec2(world) - centre) - kOcclusionRadius;
            const float hardDistPastRim =
                plain < 1.0f ? IRMath::mix(kFogRimFadeCells, distPastRim, plain) : distPastRim;
            const vec3 untreated = predictFieldColor(plain, source, unexplored, hardDistPastRim);
            const vec3 toned = IRPrefab::Fog::detail::cutCapBlend(
                untreated,
                source,
                fog.observers_.capTone(),
                treated.state_,
                treated.styledBand_
            );
            if (!colorMatches(colors[i], untreated) && colorMatches(colors[i], toned)) {
                ++capToned;
            }
        }
    }
    IR_LOG_INFO(
        "FOG-SURFACE-PROBE scene=occlusion_high_ground_soft canvas={}x{} slabTexels={} "
        "hidden={} lit={} gpuPartial={} partialBand={} dissolved={} retained={} capToned={} "
        "disagreements={} bandMin={},{} bandMax={},{}",
        textures.size_.x,
        textures.size_.y,
        slabTexels,
        hidden,
        lit,
        gpuPartial,
        partialBand,
        dissolved,
        retained,
        capToned,
        disagreements,
        bandMin.x,
        bandMin.y,
        bandMax.x,
        bandMax.y
    );
    requireSurfaceProbe(partialBand > 0, "the soft line-of-sight band is empty");
    requireSurfaceProbe(dissolved > 0, "the treatment dissolved nothing in the band");
    requireSurfaceProbe(retained > 0, "the treatment retained nothing in the band");
    requireSurfaceProbe(capToned > 0, "the treatment toned nothing in the band");
    requireSurfaceProbe(
        disagreements * 50 <= partialBand,
        "the GPU dissolve disagrees with the oracle on more than 2% of the band"
    );
    requireSurfaceProbe(
        partialBand * 10 <= slabTexels,
        "the treated band is not a thin strip of the slab"
    );
}

// A plateau's camera-facing wall texels above the foot source's ceiling.
struct ColumnTopBandCount {
    int texels_ = 0;
    // The position-only oracle reads the texel hidden: the verdict without
    // the column-top term.
    int ownHidden_ = 0;
    // The oracle with the texel's column point reads it hidden.
    int oracleHidden_ = 0;
    // The pass painted the texel the unexplored colour.
    int painted_ = 0;
    // The pass left the texel its lit colour.
    int lit_ = 0;
};

// The column-top fixture's band, GPU against oracle: on the main plateau
// every band texel is hidden by its own verdict and revealed through its
// column top, on both the oracle and the readback; on the control plateau,
// whose top no source reveals, the whole band stays painted.
void probeColumnTop() {
    ++g_fogDemo.surfaceProbe_.frame_;
    const auto &textures =
        IREntity::getComponent<C_TriangleCanvasTextures>(IRRender::getActiveCanvasEntity());
    if (g_fogDemo.surfaceProbe_.frame_ == g_fogDemo.capture_.warmupFrames_ - 2) {
        IRPrefab::Fog::setVisionCircleCeiling(1, -1.0f);
        return;
    }
    if (g_fogDemo.surfaceProbe_.frame_ == g_fogDemo.capture_.warmupFrames_ - 1) {
        textures.readEntityIdCarriers(g_fogDemo.ceiling_.uncutCarriers_);
        textures.readDistances(g_fogDemo.ceiling_.uncutDistances_);
        IRPrefab::Fog::setVisionCircleCeiling(1, kColumnTopFootCeiling);
        return;
    }
    if (g_fogDemo.surfaceProbe_.frame_ != g_fogDemo.capture_.warmupFrames_ ||
        g_fogDemo.bodyProbe_.beforeColors_.empty())
        return;
    const auto &fog = IREntity::getComponent<C_CanvasFogOfWar>(IRRender::getActiveCanvasEntity());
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
    const vec3 unexplored(fog.observers_.unexploredColor_);
    const IRPrefab::Fog::LosRasterFrame frame = IRPrefab::Fog::activeLosRasterFrame();

    const auto countBand = [&](IREntity::EntityId entity, vec2 plateauMin) {
        ColumnTopBandCount count;
        for (int y = 0; y < textures.size_.y; ++y) {
            for (int x = 0; x < textures.size_.x; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * textures.size_.x + x;
                if (!carrierIsEntity(carriers[i], entity)) {
                    continue;
                }
                // The single-canvas encoding: face slot in bits 1:0, polarity
                // flip in bit 2 (decodeSlot / decodeFlipSingle).
                const int encoded = distances[i];
                const auto face = static_cast<IRMath::FaceId>(
                    stage1->frameData_.visibleFaceIds_[encoded & 3] ^ ((encoded >> 2) & 1)
                );
                const int axis = IRMath::faceAxis(face);
                if (axis == 2) {
                    continue;
                }
                const vec3 world =
                    canvasTexelToWorld(IRMath::ivec2(x, y), encoded, stage1->frameData_);
                if (IRMath::roundHalfUp(world.z) >= kColumnTopCeilingPlaneZ) {
                    continue;
                }
                ++count.texels_;
                // The raster recovers a wall texel up to a micro cell off its
                // plane; the oracle takes the authored plane.
                vec3 facePoint = world;
                facePoint[axis] = IRMath::faceIsPositive(face)
                                      ? plateauMin[axis] + kColumnTopPlateauExtent[axis]
                                      : plateauMin[axis];
                const vec3 sample =
                    facePoint + IRMath::faceOutwardNormal(face) * IRPrefab::Fog::kFogLosFaceBias;
                const float own = IRPrefab::Fog::evalRevealSurface(fog, sample).state_;
                const float withColumnTop =
                    IRPrefab::Fog::evalRevealSurface(
                        fog,
                        sample,
                        IRPrefab::Fog::losColumnPoint(facePoint, face, frame),
                        face
                    )
                        .state_;
                count.ownHidden_ += own <= 0.0f ? 1 : 0;
                count.oracleHidden_ += withColumnTop <= 0.0f ? 1 : 0;
                count.painted_ += colorMatches(colors[i], unexplored) ? 1 : 0;
                count.lit_ += colorEquals(colors[i], g_fogDemo.bodyProbe_.beforeColors_[i]) ? 1 : 0;
            }
        }
        return count;
    };

    const ColumnTopBandCount band =
        countBand(g_fogDemo.occlusion_.columnTopPlateau_, kColumnTopPlateauMin);
    const ColumnTopBandCount control =
        countBand(g_fogDemo.occlusion_.columnTopControl_, kColumnTopControlMin);
    int controlCap = 0, controlCore = 0, controlHollow = 0;
    const IREntity::EntityId controlId = g_fogDemo.occlusion_.columnTopControl_;
    requireSurfaceProbe(
        g_fogDemo.ceiling_.uncutCarriers_.size() == carriers.size(),
        "column-top control missing"
    );
    for (std::size_t i = 0; i < carriers.size(); ++i) {
        controlCap += carrierIsEntity(carriers[i], controlId) &&
                              (carriers[i].y & IRRender::kEntityIdCutFaceMaskInHighWord) != 0u
                          ? 1
                          : 0;
        if (carrierIsEntity(g_fogDemo.ceiling_.uncutCarriers_[i], controlId)) {
            const vec3 world = canvasTexelToWorld(
                IRMath::ivec2(i % textures.size_.x, i / textures.size_.x),
                g_fogDemo.ceiling_.uncutDistances_[i],
                stage1->frameData_
            );
            if (world.z > kColumnTopCeilingPlaneZ + 1.0f &&
                world.z < kColumnTopGroundPlaneZ - 1.0f) {
                ++controlCore;
                controlHollow += carrierIsEntity(carriers[i], controlId) ? 0 : 1;
            }
        }
    }
    IR_LOG_INFO(
        "FOG-SURFACE-PROBE scene=occlusion_column_top controlCap={} controlCore={} "
        "controlHollow={}",
        controlCap,
        controlCore,
        controlHollow
    );
    IR_LOG_INFO(
        "FOG-SURFACE-PROBE scene=occlusion_column_top canvas={}x{} bandTexels={} "
        "bandOwnHidden={} bandOracleHidden={} bandPainted={} bandLit={} controlTexels={} "
        "controlOracleHidden={} controlPainted={}",
        textures.size_.x,
        textures.size_.y,
        band.texels_,
        band.ownHidden_,
        band.oracleHidden_,
        band.painted_,
        band.lit_,
        control.texels_,
        control.oracleHidden_,
        control.painted_
    );
    requireSurfaceProbe(band.texels_ > 0, "the main plateau has no band texels");
    requireSurfaceProbe(
        band.ownHidden_ > 0,
        "the band is not hidden by its own verdict: the fixture no longer needs the column top"
    );
    requireSurfaceProbe(
        band.oracleHidden_ == 0,
        "the oracle leaves a band texel hidden under a revealed column top"
    );
    requireSurfaceProbe(
        band.painted_ == 0,
        "the pass painted a band texel under a revealed column top"
    );
    requireSurfaceProbe(
        control.texels_ == 0 && controlCap > 0 && controlCore > 0 && controlHollow == 0,
        "the control plateau must be absent above the ceiling and closed below it"
    );
}

// A gated vision circle for the --occlusion scenes: the plain disc (no height
// cost) so line of sight is the only term that differs between scenes.
// Returns its slot.
int addOcclusionSource(
    vec2 center, float observerZ, float radius, bool lineOfSight, float edge = kFogVisionEdgeDefault
) {
    const int slot = IRPrefab::Fog::addVisionCircle(center.x, center.y, radius, edge, observerZ);
    IR_ASSERT(slot >= 0, "occlusion scene vision circle was rejected");
    if (lineOfSight) {
        IRPrefab::Fog::setVisionCircleLineOfSight(
            slot,
            kOcclusionEyeHeight,
            g_fogDemo.occlusion_.losSoftness_
        );
    }
    return slot;
}

// A FIELD voxel box centred on @p center: the --occlusion scenes' terrain.
IREntity::EntityId createOcclusionTerrain(vec3 center, IRMath::ivec3 size, Color color) {
    return IREntity::createEntity(
        C_LocalTransform{center},
        C_VoxelSetNew{size, color, true},
        C_FogField{}
    );
}

// A column-top plateau whose drawn boxes start at @p minXY and stand on the
// ground slab's top plane.
IREntity::EntityId createColumnTopPlateau(vec2 minXY, Color color) {
    const vec3 firstVoxel(minXY, kColumnTopTopPlaneZ);
    return createOcclusionTerrain(
        firstVoxel + vec3(kColumnTopPlateauSize - IRMath::ivec3(1)) * 0.5f,
        kColumnTopPlateauSize,
        color
    );
}

void createOcclusionWall(IRMath::ivec3 size) {
    createOcclusionTerrain(kOcclusionRidgeCenter, size, kOcclusionRidgeColor);
}

OcclusionScene parseOcclusionScene(const std::string &name) {
    if (name == "ground")
        return OcclusionScene::GROUND;
    if (name == "high-ground")
        return OcclusionScene::HIGH_GROUND;
    if (name == "blocker")
        return OcclusionScene::BLOCKER;
    if (name == "blocker-inert")
        return OcclusionScene::BLOCKER_INERT;
    if (name == "two-sources")
        return OcclusionScene::TWO_SOURCES;
    if (name == "flat")
        return OcclusionScene::FLAT;
    if (name == "ground-los-off")
        return OcclusionScene::GROUND_LOS_OFF;
    if (name == "column-top")
        return OcclusionScene::COLUMN_TOP;
    return OcclusionScene::NONE;
}
void initOcclusionScene() {
    g_fogDemo.occlusion_.slab_ = createEdgeGroundSlab();
    IRPrefab::Fog::clearVisionCircles();
    if (g_fogDemo.ceiling_.revealTreatment_) {
        IRPrefab::Fog::setRevealSurfaceTreatment(kRevealTreatmentDensity, kRevealTreatmentTone);
    }
    switch (g_fogDemo.occlusion_.scene_) {
    case OcclusionScene::GROUND:
    case OcclusionScene::GROUND_LOS_OFF:
        createOcclusionWall(kOcclusionRidgeSize);
        addOcclusionSource(
            kOcclusionGroundObserver,
            kOcclusionGroundZ,
            kOcclusionRadius,
            g_fogDemo.occlusion_.scene_ == OcclusionScene::GROUND
        );
        break;
    case OcclusionScene::HIGH_GROUND:
        createOcclusionWall(kOcclusionRidgeSize);
        addOcclusionSource(
            vec2(kOcclusionRidgeObserver),
            kOcclusionRidgeObserver.z,
            kOcclusionRadius,
            true
        );
        break;
    case OcclusionScene::BLOCKER:
    case OcclusionScene::BLOCKER_INERT: {
        // FIELD: the ridge is terrain, the same tier as the voxel ridge wall.
        const IREntity::EntityId blocker = IREntity::createEntity(
            C_LocalTransform{kOcclusionBlockerCenter},
            C_ShapeDescriptor{
                IRRender::ShapeType::BOX,
                kOcclusionBlockerSize,
                kOcclusionBlockerColor
            },
            C_FogField{}
        );
        IREntity::setComponent(
            blocker,
            C_LightBlocker{g_fogDemo.occlusion_.scene_ == OcclusionScene::BLOCKER, false, 1.0f}
        );
        addOcclusionSource(kOcclusionGroundObserver, kOcclusionGroundZ, kOcclusionRadius, true);
        break;
    }
    case OcclusionScene::TWO_SOURCES:
        createOcclusionWall(kOcclusionLongWallSize);
        addOcclusionSource(kOcclusionSourceA, kOcclusionGroundZ, kOcclusionTwoSourcesRadius, true);
        addOcclusionSource(kOcclusionSourceB, kOcclusionGroundZ, kOcclusionTwoSourcesRadius, true);
        break;
    case OcclusionScene::FLAT:
        addOcclusionSource(vec2(0.0f), kOcclusionGroundZ, kOcclusionRadius, true);
        break;
    case OcclusionScene::COLUMN_TOP: {
        g_fogDemo.occlusion_.columnTopPlateau_ =
            createColumnTopPlateau(kColumnTopPlateauMin, kColumnTopPlateauColor);
        g_fogDemo.occlusion_.columnTopControl_ =
            createColumnTopPlateau(kColumnTopControlMin, kColumnTopControlColor);
        addOcclusionSource(
            kColumnTopTopObserver,
            kColumnTopTopPlaneZ,
            kColumnTopTopRadius,
            true,
            kColumnTopEdge
        );
        const int footSlot = addOcclusionSource(
            kColumnTopFootObserver,
            kColumnTopGroundPlaneZ,
            kColumnTopFootRadius,
            true,
            kColumnTopEdge
        );
        IRPrefab::Fog::setVisionCircleCeiling(footSlot, kColumnTopFootCeiling);
        break;
    }
    case OcclusionScene::NONE:
        break;
    }
}

#endif
