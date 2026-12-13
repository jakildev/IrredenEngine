#ifndef COMPONENT_TRIANGLE_CANVAS_TEXTURES_H
#define COMPONENT_TRIANGLE_CANVAS_TEXTURES_H

#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>

#include <irreden/render/texture.hpp>
#include <irreden/render/components/canvas_shape_geometry.hpp>

#include <cstdint>
#include <utility>
#include <vector>

namespace IRComponents {

// Factories for the trixel-canvas texture triple (color / distance / entity-id).
// Centralized here so C_TriangleCanvasTextures and C_PerAxisTrixelCanvases
// used by smooth camera Z-yaw cannot drift on format / wrap / filter — a
// silent mismatch between the two would corrupt the per-axis distance composite.
namespace detail {

inline std::pair<IRRender::ResourceId, IRRender::Texture2D *>
makeCanvasColorTexture(IRMath::ivec2 size) {
    return IRRender::createResource<IRRender::Texture2D>(
        IRRender::TextureKind::TEXTURE_2D,
        size.x,
        size.y,
        IRRender::TextureFormat::RGBA8,
        IRRender::TextureWrap::REPEAT,
        IRRender::TextureFilter::NEAREST
    );
}

inline std::pair<IRRender::ResourceId, IRRender::Texture2D *>
makeCanvasDistanceTexture(IRMath::ivec2 size) {
    return IRRender::createResource<IRRender::Texture2D>(
        IRRender::TextureKind::TEXTURE_2D,
        size.x,
        size.y,
        IRRender::TextureFormat::R32I,
        IRRender::TextureWrap::REPEAT,
        IRRender::TextureFilter::NEAREST
    );
}

inline std::pair<IRRender::ResourceId, IRRender::Texture2D *>
makeCanvasEntityIdTexture(IRMath::ivec2 size) {
    return IRRender::createResource<IRRender::Texture2D>(
        IRRender::TextureKind::TEXTURE_2D,
        size.x,
        size.y,
        IRRender::TextureFormat::RG32UI,
        IRRender::TextureWrap::CLAMP_TO_EDGE,
        IRRender::TextureFilter::NEAREST
    );
}

inline void readCanvasColors(
    const IRRender::Texture2D *texture, IRMath::ivec2 size, std::vector<IRMath::Color> &out
) {
    out.resize(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y));
    texture->getSubImage2D(
        0,
        0,
        size.x,
        size.y,
        IRRender::PixelDataFormat::RGBA,
        IRRender::PixelDataType::UNSIGNED_BYTE,
        out.data()
    );
}

inline void
readCanvasDistances(const IRRender::Texture2D *texture, IRMath::ivec2 size, std::vector<int> &out) {
    out.resize(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y));
    texture->getSubImage2D(
        0,
        0,
        size.x,
        size.y,
        IRRender::PixelDataFormat::RED_INTEGER,
        IRRender::PixelDataType::INT32,
        out.data()
    );
}

inline void readCanvasEntityIds(
    const IRRender::Texture2D *texture, IRMath::ivec2 size, std::vector<IRMath::uvec2> &out
) {
    out.resize(static_cast<std::size_t>(size.x) * static_cast<std::size_t>(size.y));
    texture->getSubImage2D(
        0,
        0,
        size.x,
        size.y,
        IRRender::PixelDataFormat::RG_INTEGER,
        IRRender::PixelDataType::UINT32,
        out.data()
    );
}

// Full entity ids, row-major: one raw carrier readback decoded on the CPU
// through IRRender::decodeCarrierEntityId, which strips every carrier field.
inline void readCanvasDecodedEntityIds(
    const IRRender::Texture2D *texture, IRMath::ivec2 size, std::vector<IREntity::EntityId> &out
) {
    std::vector<IRMath::uvec2> carriers;
    readCanvasEntityIds(texture, size, carriers);
    out.resize(carriers.size());
    for (std::size_t i = 0; i < carriers.size(); ++i) {
        out[i] = static_cast<IREntity::EntityId>(IRRender::decodeCarrierEntityId(carriers[i]));
    }
}

// Hi-Z (hierarchical max-depth) mip chain over the distance texture, for the
// voxel-pool occlusion cull (docs/design/voxel-occlusion-culling.md).
// Returns the DOWNSAMPLED levels 1..N only — conceptual level 0 IS the
// canvas's own R32I distance texture, so the full-res copy is avoided. Each
// returned level is ceil(prev / 2) in each axis (ceil-division so every source
// texel maps into exactly one destination texel's 2x2 footprint; see
// c_build_distance_hiz.glsl), R32I to match the distance encoding, down to 1x1.
// A 1x1-or-smaller canvas yields an empty chain.
inline std::vector<std::pair<IRRender::ResourceId, IRRender::Texture2D *>>
makeHiZMipChain(IRMath::ivec2 size) {
    std::vector<std::pair<IRRender::ResourceId, IRRender::Texture2D *>> mips;
    IRMath::ivec2 levelSize = size;
    while (levelSize.x > 1 || levelSize.y > 1) {
        levelSize = IRMath::ivec2(
            IRMath::max(1, (levelSize.x + 1) / 2),
            IRMath::max(1, (levelSize.y + 1) / 2)
        );
        mips.push_back(
            IRRender::createResource<IRRender::Texture2D>(
                IRRender::TextureKind::TEXTURE_2D,
                levelSize.x,
                levelSize.y,
                IRRender::TextureFormat::R32I,
                IRRender::TextureWrap::CLAMP_TO_EDGE,
                IRRender::TextureFilter::NEAREST
            )
        );
    }
    return mips;
}

} // namespace detail

// What a distance writer stores into a canvas, as the sun-shadow pass sees it.
// A cardinal voxel surface carries the entity-id cardinal-voxel bit (and no
// fog cut-face bit), which lighting skips on a cardinal surface-lit frame;
// every other occupied texel needs a sun-shadow query.
enum class CanvasDistanceContent { CARDINAL_VOXEL_SURFACE, QUERIED };

struct C_TriangleCanvasTextures {
    IRMath::ivec2 size_;
    CanvasShapeGeometry shapeGeometry_;
    std::pair<IRRender::ResourceId, IRRender::Texture2D *> textureTriangleColors_;

  private:
    // Private so every distance write goes through a mutator that records
    // holdsQueriedContent(); getTextureDistances() hands out a const texture,
    // which admits reads and GPU image binds only.
    std::pair<IRRender::ResourceId, IRRender::Texture2D *> m_textureTriangleDistances;

  public:
    std::pair<IRRender::ResourceId, IRRender::Texture2D *> textureTriangleEntityIds_;
    // Hi-Z max-depth mip chain over getTextureDistances().
    // Conceptual level 0 IS getTextureDistances(); these are the downsampled
    // levels 1..N (each ceil(prev / 2), R32I), holding the per-texel MAX
    // (farthest) encoded distance over the source footprint. Built and consumed within
    // VOXEL_TO_TRIXEL_STAGE_1 after its full depth pass, before the election/color compact.
    // Empty/background texels carry the 65535 sentinel — the largest encoded value — so any
    // footprint that still sees background keeps the max at 65535 = "never occlude", the
    // conservative direction.
    std::vector<std::pair<IRRender::ResourceId, IRRender::Texture2D *>> hiZMips_;

    // Subdivision factor this canvas actually rastered its voxel pool at this
    // frame, stamped by VOXEL_TO_TRIXEL_STAGE_1 after the per-canvas
    // subdivision cap. For a DETACHED canvas this can be below the
    // global IRRender::getVoxelRenderEffectiveSubdivisions() because the cap
    // keeps the model-space lattice inside the fixed canvas. The detached
    // composite (ENTITY_CANVAS_TO_FRAMEBUFFER) reads it to rescale the canvas's
    // model-frame depth into the shared framebuffer depth units (which run at
    // the global effSub × 4 encode scale) so a world-placed detached solid
    // depth-sorts against the floor / GRID solids correctly under zoom. 0 =
    // the canvas did not raster a voxel pool this frame (pure SDF / text
    // overlay) — the composite then keeps the raw offset.
    int renderedSubdivisions_ = 0;
    std::pair<IRRender::ResourceId, IRRender::Buffer *> sourceFaces_{0, nullptr};
    std::size_t sourceFaceCapacity_ = 0;
    std::pair<IRRender::ResourceId, IRRender::Buffer *> sourceFaceOrder_{0, nullptr};
    std::uint32_t sourceFaceOrderCapacity_ = 0;
    IRMath::vec4 sourceFaceRotation_{0.0f, 0.0f, 0.0f, 1.0f};

    // View-local offset from rounded raster centers to resampled cell centers.
    // Placement, depth, lighting and resampled casting consume the same phase,
    // and a shape rastered into the canvas snaps to the same lattice (the
    // shape pass drops the phase from its owner offset before the raster
    // rounds it), so both producers display at integer + phase.
    IRMath::vec3 renderedCellOffset_{0.0f};

    // Detached voxel display reconstructs undilated local triangle footprints.
    // RECTANGULAR is a raw-trixel debug override for that producer. Do not
    // mix SDF/text into revoxelized voxel canvases; their storage differs.
    IRRender::TrixelSampleLayout sampleLayout_ = IRRender::TrixelSampleLayout::LOCAL_TRIANGLES;
    // Effective producer layout; the composite must follow the stored data
    // when an owner switches away from revoxelization.
    IRRender::TrixelSampleLayout renderedSampleLayout_ = IRRender::TrixelSampleLayout::RECTANGULAR;

    // No-priority perf fast-path signal. Stamped each frame by
    // VOXEL_TO_TRIXEL_STAGE_1 from the canvas pool's per-trixel-priority
    // aggregate: 1 iff some voxel drawn into this canvas carries a non-zero
    // per-trixel priority, else 0. Published into the finalization UBO
    // (FrameDataTrixelToFramebuffer::anyPerTrixelPriority_) by both the main
    // gather (TRIXEL_TO_FRAMEBUFFER) and the detached composite
    // (ENTITY_CANVAS_TO_FRAMEBUFFER), gating the shader's entity-id decode read.
    // 0 = fast path (skip the read on non-hovered fragments). Same per-frame
    // stamp lifecycle as renderedSubdivisions_ (0 when no voxel pool rastered).
    int anyPerTrixelPriority_ = 0;

    // TRIXEL_GLITCH's images, allocated by that pass on the main canvas's first
    // enabled frame and dropped by a resize so they return at the new size:
    // the colour destination it swaps with textureTriangleColors_ after each
    // dispatch, and the colour and entity-id planes as they stood at the start
    // of the current period tick. Null on every other canvas.
    std::pair<IRRender::ResourceId, IRRender::Texture2D *> glitchScratchColors_{0, nullptr};
    std::pair<IRRender::ResourceId, IRRender::Texture2D *> glitchHistoryColors_{0, nullptr};
    std::pair<IRRender::ResourceId, IRRender::Texture2D *> glitchHistoryEntityIds_{0, nullptr};
    std::pair<IRRender::ResourceId, IRRender::Texture2D *> glitchSourceLitColors_{0, nullptr};
    std::pair<IRRender::ResourceId, IRRender::Texture2D *> glitchPresentationOverrides_{0, nullptr};

    C_TriangleCanvasTextures(IRMath::ivec2 size)
        : size_{size}
        , textureTriangleColors_{detail::makeCanvasColorTexture(size)}
        , m_textureTriangleDistances{detail::makeCanvasDistanceTexture(size)}
        , textureTriangleEntityIds_{detail::makeCanvasEntityIdTexture(size)}
        , hiZMips_{detail::makeHiZMipChain(size)} {}

    C_TriangleCanvasTextures() {}

    void onDestroy() {
        shapeGeometry_.onDestroy();
        if (sourceFaces_.second != nullptr)
            IRRender::destroyResource<IRRender::Buffer>(sourceFaces_.first);
        if (sourceFaceOrder_.second != nullptr)
            IRRender::destroyResource<IRRender::Buffer>(sourceFaceOrder_.first);
        destroyBackingTextures();
    }

    void resizeBacking(IRMath::ivec2 size) {
        if (size == size_)
            return;
        auto colors = detail::makeCanvasColorTexture(size);
        auto distances = detail::makeCanvasDistanceTexture(size);
        auto ids = detail::makeCanvasEntityIdTexture(size);
        auto mips = detail::makeHiZMipChain(size);
        destroyBackingTextures();
        textureTriangleColors_ = colors;
        m_textureTriangleDistances = distances;
        textureTriangleEntityIds_ = ids;
        hiZMips_ = std::move(mips);
        size_ = size;
        shapeGeometry_.reset();
        clear();
        for (const auto &mip : hiZMips_) {
            mip.second->clear(
                IRRender::PixelDataFormat::RED_INTEGER,
                IRRender::PixelDataType::INT32,
                &IRMath::ivec1(IRConstants::kTrixelDistanceMaxDistance)[0]
            );
        }
    }

    bool hasGlitchImages() const {
        return glitchScratchColors_.second != nullptr;
    }

    bool hasGlitchPresentationImages() const {
        return glitchSourceLitColors_.second != nullptr;
    }

    // Adds the three ordinary glitch images without replacing presentation
    // images that an earlier lighting tick may already have written.
    void createGlitchImages() {
        destroyOrdinaryGlitchImages();
        glitchScratchColors_ = detail::makeCanvasColorTexture(size_);
        glitchHistoryColors_ = detail::makeCanvasColorTexture(size_);
        glitchHistoryEntityIds_ = detail::makeCanvasEntityIdTexture(size_);
    }

    bool ensureGlitchPresentationImages() {
        if (hasGlitchPresentationImages()) {
            return false;
        }
        destroyGlitchPresentationImages();
        glitchSourceLitColors_ = detail::makeCanvasColorTexture(size_);
        glitchPresentationOverrides_ = detail::makeCanvasColorTexture(size_);
        return true;
    }

    // Publishes the glitch output as the live colour plane; the previous live
    // plane becomes the next destination. Both are owned here either way.
    void swapGlitchScratchColors() {
        IR_ASSERT(hasGlitchImages(), "swapGlitchScratchColors: no glitch images");
        std::swap(textureTriangleColors_, glitchScratchColors_);
    }

    // Number of downsampled Hi-Z levels (levels 1..N). Level 0 is
    // getTextureDistances(); the cull samples whichever level's texel footprint
    // covers a pool-chunk's iso AABB.
    int hiZMipCount() const {
        return static_cast<int>(hiZMips_.size());
    }

    // Downsampled Hi-Z level `mip` (0-based over hiZMips_, i.e. conceptual mip
    // level `mip + 1`). Level 0 of the pyramid is getTextureDistances().
    const IRRender::Texture2D *getHiZMip(int mip) const {
        IR_ASSERT(mip < hiZMipCount(), "getHiZMip: mip out of range");
        return hiZMips_[mip].second;
    }

    const IRRender::Texture2D *getTextureColors() const {
        return textureTriangleColors_.second;
    }

    IRRender::Texture2D *getTextureColorsForGeometryWrite() {
        shapeGeometry_.invalidateSamples();
        return textureTriangleColors_.second;
    }

    const IRRender::Texture2D *getTextureDistances() const {
        return m_textureTriangleDistances.second;
    }

    const IRRender::Texture2D *getTextureEntityIds() const {
        return textureTriangleEntityIds_.second;
    }

    void bind(int textureUnitColors, int textureUnitDistances) const {
        textureTriangleColors_.second->bind(textureUnitColors);
        m_textureTriangleDistances.second->bind(textureUnitDistances);
    }

    void bind(int textureUnitColors, int textureUnitDistances, int textureUnitEntityIds) const {
        textureTriangleColors_.second->bind(textureUnitColors);
        m_textureTriangleDistances.second->bind(textureUnitDistances);
        textureTriangleEntityIds_.second->bind(textureUnitEntityIds);
    }

    // Whether the distance texture may hold a texel that needs a sun-shadow
    // query. COMPUTE_SUN_SHADOW skips the main canvas on a cardinal
    // surface-lit frame when this is false. Every distance write records into
    // it — GPU writers through bindDistancesForWrite / bindAsCompositeTarget,
    // CPU writers through this component's distance mutators — and only
    // clearDistancesToEmpty resets it. A writer that binds the distance texture any other way
    // leaves stale sun-shadow texels visible on such a frame.
    bool holdsQueriedContent() const {
        return m_holdsQueriedContent;
    }

    void bindDistancesForWrite(
        int unit, IRRender::TextureAccess access, CanvasDistanceContent content
    ) const {
        recordDistanceContent(content);
        m_textureTriangleDistances.second->bindAsImage(unit, access, IRRender::TextureFormat::R32I);
    }

    // Texture-unit bind of this canvas as the destination of a canvas-onto-canvas
    // composite (TRIXEL_TO_TRIXEL writes the parent's colour and distance).
    void bindAsCompositeTarget(int textureUnitColors, int textureUnitDistances) const {
        recordDistanceContent(CanvasDistanceContent::QUERIED);
        bind(textureUnitColors, textureUnitDistances);
    }

    // Resets distances to the empty sentinel through the device clear, which
    // also mirrors the sentinel into the image-atomic scratch that
    // imageAtomicMin writers compare against (Texture2D::clear does not
    // reliably clear an R32I texture on Metal).
    void clearDistancesToEmpty() const {
        static constexpr std::int32_t kDistanceClear =
            static_cast<std::int32_t>(IRConstants::kTrixelDistanceMaxDistance);
        shapeGeometry_.invalidateSamples();
        IRRender::device()->clearTexImage(m_textureTriangleDistances.second, 0, &kDistanceClear);
        m_holdsQueriedContent = false;
    }

    // Every Texture2D::clear-based clear records QUERIED rather than
    // resetting: that clear is unreliable for R32I on Metal, and
    // clearDistanceTexture stores 65534, which lighting reads as occupied.
    void clear() const {
        recordDistanceContent(CanvasDistanceContent::QUERIED);
        shapeGeometry_.invalidateSamples();
        textureTriangleColors_.second->clear(
            IRRender::PixelDataFormat::RGBA,
            IRRender::PixelDataType::UNSIGNED_BYTE,
            &IRMath::u8vec4(0, 0, 0, 0)[0]
        );
        m_textureTriangleDistances.second->clear(
            IRRender::PixelDataFormat::RED_INTEGER,
            IRRender::PixelDataType::INT32,
            &IRMath::ivec1(IRConstants::kTrixelDistanceMaxDistance)[0]
        );
        IRMath::uvec2 zero{0u, 0u};
        textureTriangleEntityIds_.second
            ->clear(IRRender::PixelDataFormat::RG_INTEGER, IRRender::PixelDataType::UINT32, &zero);
    }

    void clearWithColor(const IRMath::Color &color) const {
        recordDistanceContent(CanvasDistanceContent::QUERIED);
        shapeGeometry_.invalidateSamples();
        textureTriangleColors_.second->clear(
            IRRender::PixelDataFormat::RGBA,
            IRRender::PixelDataType::UNSIGNED_BYTE,
            &color
        );
        clearDistanceTexture();
    }

    void clearWithColorData(IRMath::ivec2 size, const std::vector<IRMath::Color> &colorData) const {
        recordDistanceContent(CanvasDistanceContent::QUERIED);
        shapeGeometry_.invalidateSamples();
        textureTriangleColors_.second->subImage2D(
            0,
            0,
            size.x,
            size.y,
            IRRender::PixelDataFormat::RGBA,
            IRRender::PixelDataType::UNSIGNED_BYTE,
            colorData.data()
        );
        clearDistanceTexture();
    }

    void setTrixel(IRMath::ivec2 index, IRMath::Color color, int distance = 0) {
        recordDistanceContent(CanvasDistanceContent::QUERIED);
        shapeGeometry_.invalidateSamples();
        textureTriangleColors_.second->subImage2D(
            index.x,
            index.y,
            1,
            1,
            IRRender::PixelDataFormat::RGBA,
            IRRender::PixelDataType::UNSIGNED_BYTE,
            &color
        );
        m_textureTriangleDistances.second->subImage2D(
            index.x,
            index.y,
            1,
            1,
            IRRender::PixelDataFormat::RED_INTEGER,
            IRRender::PixelDataType::INT32,
            &distance
        );
    }

    IREntity::EntityId readEntityIdAt(IRMath::ivec2 trixelPos) const {
        if (trixelPos.x < 0 || trixelPos.x >= size_.x || trixelPos.y < 0 ||
            trixelPos.y >= size_.y) {
            return IREntity::kNullEntity;
        }
        IRMath::uvec2 packed{0u, 0u};
        textureTriangleEntityIds_.second->getSubImage2D(
            trixelPos.x,
            trixelPos.y,
            1,
            1,
            IRRender::PixelDataFormat::RG_INTEGER,
            IRRender::PixelDataType::UINT32,
            &packed
        );
        // Strip the per-trixel priority carrier before reconstructing the
        // 64-bit id — same chokepoint as getEntityIdAtMouseTrixel.
        return static_cast<IREntity::EntityId>(IRRender::decodeCarrierEntityId(packed));
    }

    // Raw entity-id carrier words (.x = low word, .y = high word with the
    // priority / fog carrier bits still set), row-major over the whole canvas.
    // One full-texture GPU readback: for probes and tests, never per frame.
    void readEntityIdCarriers(std::vector<IRMath::uvec2> &out) const {
        detail::readCanvasEntityIds(textureTriangleEntityIds_.second, size_, out);
    }

    // Decoded entity ids — readEntityIdAt for every texel, in readEntityIdCarriers'
    // row-major order, from that same single readback. Match identity here;
    // read the raw carriers only for their carrier fields.
    void readEntityIds(std::vector<IREntity::EntityId> &out) const {
        detail::readCanvasDecodedEntityIds(textureTriangleEntityIds_.second, size_, out);
    }

    // RGBA8 colour texels, row-major over the whole canvas — the same
    // full-texture readback contract as readEntityIdCarriers.
    void readColors(std::vector<IRMath::Color> &out) const {
        detail::readCanvasColors(textureTriangleColors_.second, size_, out);
    }

    // readColors after a full GPU flush, so a read issued mid-frame (a probe
    // spliced between two render systems) observes every encoder queued
    // before it: Metal commits and waits, OpenGL glFinish-es. A full flush
    // per call — debug probes only.
    void readColorsSynced(std::vector<IRMath::Color> &out) const {
        IRRender::device()->finish();
        readColors(out);
    }

    // Encoded distance texels (depth, riser flip, face slot), row-major over
    // the whole canvas — the same full-texture readback contract as
    // readEntityIdCarriers.
    void readDistances(std::vector<int> &out) const {
        detail::readCanvasDistances(m_textureTriangleDistances.second, size_, out);
    }

    // TRIXEL_GLITCH's readbacks, same contract as readColors. Right after an
    // enabled frame's swap the scratch plane holds that frame's pre-glitch
    // colour, which is the kernel's input.
    void readGlitchInputColors(std::vector<IRMath::Color> &out) const {
        detail::readCanvasColors(glitchScratchColors_.second, size_, out);
    }

    void readGlitchHistoryColors(std::vector<IRMath::Color> &out) const {
        detail::readCanvasColors(glitchHistoryColors_.second, size_, out);
    }

    void readGlitchHistoryEntityIdCarriers(std::vector<IRMath::uvec2> &out) const {
        detail::readCanvasEntityIds(glitchHistoryEntityIds_.second, size_, out);
    }

    void readGlitchSourceLitColors(std::vector<IRMath::Color> &out) const {
        detail::readCanvasColors(glitchSourceLitColors_.second, size_, out);
    }

    void readGlitchPresentationOverrides(std::vector<IRMath::Color> &out) const {
        detail::readCanvasColors(glitchPresentationOverrides_.second, size_, out);
    }

    // Row-major encoded distances over the `size` box at `origin`.
    void writeDistances(IRMath::ivec2 origin, IRMath::ivec2 size, const int *distances) const {
        recordDistanceContent(CanvasDistanceContent::QUERIED);
        shapeGeometry_.invalidateSamples();
        m_textureTriangleDistances.second->subImage2D(
            origin.x,
            origin.y,
            size.x,
            size.y,
            IRRender::PixelDataFormat::RED_INTEGER,
            IRRender::PixelDataType::INT32,
            distances
        );
    }

    void clearDistances() const {
        recordDistanceContent(CanvasDistanceContent::QUERIED);
        shapeGeometry_.invalidateSamples();
        m_textureTriangleDistances.second->clear(
            IRRender::PixelDataFormat::RED_INTEGER,
            IRRender::PixelDataType::INT32,
            &IRMath::ivec1(IRConstants::kTrixelDistanceMaxDistance)[0]
        );
    }

    void saveAsPNG() {}

  private:
    // Starts true: a new texture's contents are undefined until the first
    // clearDistancesToEmpty.
    mutable bool m_holdsQueriedContent = true;

    void recordDistanceContent(CanvasDistanceContent content) const {
        if (content == CanvasDistanceContent::QUERIED) {
            m_holdsQueriedContent = true;
        }
    }

    void destroyBackingTextures() {
        IRRender::destroyResource<IRRender::Texture2D>(textureTriangleColors_.first);
        IRRender::destroyResource<IRRender::Texture2D>(m_textureTriangleDistances.first);
        IRRender::destroyResource<IRRender::Texture2D>(textureTriangleEntityIds_.first);
        for (const auto &mip : hiZMips_) {
            IRRender::destroyResource<IRRender::Texture2D>(mip.first);
        }
        destroyGlitchImages();
    }

    void destroyGlitchImages() {
        destroyOrdinaryGlitchImages();
        destroyGlitchPresentationImages();
    }

    void destroyOrdinaryGlitchImages() {
        for (auto *image :
             {&glitchScratchColors_, &glitchHistoryColors_, &glitchHistoryEntityIds_}) {
            destroyGlitchImage(*image);
        }
    }

    void destroyGlitchPresentationImages() {
        for (auto *image : {&glitchSourceLitColors_, &glitchPresentationOverrides_}) {
            destroyGlitchImage(*image);
        }
    }

    void destroyGlitchImage(std::pair<IRRender::ResourceId, IRRender::Texture2D *> &image) {
        if (image.second != nullptr) {
            IRRender::destroyResource<IRRender::Texture2D>(image.first);
        }
        image = {0, nullptr};
    }

    // Clears to kTrixelDistanceMaxDistance - 1 (= 65534) rather than
    // kTrixelDistanceMaxDistance (= 65535). This predates the introduction of
    // the public clearDistances() helper; the shader's "empty pixel" sentinel
    // is 65535, so this value is one step below the canonical empty state.
    //
    // When invoked via clearCanvasWithBackground() → clearCanvasAndDistances(),
    // the 65534 value is immediately overwritten by the unconditional
    // clearDistancesToEmpty() call at the end of clearCanvasAndDistances(),
    // which restores kTrixelDistanceMaxDistance (65535) on every frame. The
    // redundant GPU clear here is negligible in cost but retained for correctness
    // on call-sites (e.g. entity_trixel_canvas.hpp) that invoke clearWithColor()
    // or clearWithColorData() without a subsequent clearDistances().
    void clearDistanceTexture() const {
        shapeGeometry_.invalidateSamples();
        m_textureTriangleDistances.second->clear(
            IRRender::PixelDataFormat::RED_INTEGER,
            IRRender::PixelDataType::INT32,
            &IRMath::ivec1(IRConstants::kTrixelDistanceMaxDistance - 1)[0]
        );
    }
};

} // namespace IRComponents

#endif /* COMPONENT_TRIANGLE_CANVAS_TEXTURES_H */
