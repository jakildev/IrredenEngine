#ifndef SYSTEM_SPRITES_TO_SCREEN_H
#define SYSTEM_SPRITES_TO_SCREEN_H

#include <irreden/ir_system.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/shader.hpp>
#include <irreden/render/shader_names.hpp>
#include <irreden/render/vao.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_sprite.hpp>
#include <irreden/render/texture.hpp>

#include <algorithm>
#include <cstddef>
#include <vector>

using namespace IRMath;

namespace IRSystem {

/// Screen-composite sprite pass. Iterates entities with C_Sprite +
/// C_WorldTransform, computes an iso-projected screen position and
/// depth for each, sorts back-to-front grouped by atlas texture, and
/// issues one drawArraysInstanced call per atlas. Sprites bypass the
/// trixel pipeline entirely — alpha-
/// blended quads land directly on the default framebuffer at the
/// FRAMEBUFFER_TO_SCREEN pipeline stage, after the trixel composite
/// finishes.
///
/// CPU-side ordering: entries sort first by texture handle (sprites
/// sharing one atlas pack into a single drawArraysInstanced call) then
/// by iso depth descending (back-to-front so nearer sprites land on top
/// within an atlas). Strict global back-to-front across atlases is
/// deferred to a future multi-atlas / bindless pass; v1 documents that
/// authors who need pixel-perfect z-ordering across sheets should keep
/// co-depth sprites on the same atlas.
template <> struct System<SPRITE_TO_SCREEN> {
    /// SSBO capacity in sprite instances. Set high enough that v1 demos
    /// never trip the cap; sprites past the cap are silently dropped with
    /// a one-shot warning. Bumping this is a no-op for runtimes with
    /// fewer sprites — the SSBO is sized once at system create.
    static constexpr std::size_t kMaxSprites = 4096;

    struct Group {
        IRRender::ResourceId textureHandle_;
        std::size_t firstEntry_;
        std::size_t count_;
    };

    IRRender::Buffer *frameDataBuf_ = nullptr;
    IRRender::Buffer *instancesBuf_ = nullptr;
    IRRender::ShaderProgram *program_ = nullptr;
    IRRender::VAO *quadVao_ = nullptr;
    bool overflowWarned_ = false;
    IRRender::FrameDataSpritesToScreen frameData_{};
    std::vector<IRRender::SpriteRenderEntry> entries_;
    std::vector<IRRender::GpuSpriteInstance> gpuScratch_;
    std::vector<Group> groups_;
    /// Cached at beginTick so per-sprite ticks don't repeat the lookup or
    /// the screen-residual call. `gameGridOrigin_` is the screen
    /// position of the framebuffer's game-pixel grid origin — sprites with
    /// `screenPixelSmooth_ = false` snap their anchor to this grid so they
    /// stay pixel-locked to the world the trixel composite paints.
    vec2 gameGridOrigin_{0.0f};
    vec2 scaleFactor_{1.0f};

    void tick(
        const IRComponents::C_Sprite &sprite, const IRComponents::C_WorldTransform &worldTransform
    ) {
        if (sprite.textureHandle_ == 0) {
            return;
        }
        if (entries_.size() >= kMaxSprites) {
            if (!overflowWarned_) {
                IR_LOG_WARN(
                    "SpritesToScreen: sprite count exceeded kMaxSprites={} — extras "
                    "dropped this frame",
                    kMaxSprites
                );
                overflowWarned_ = true;
            }
            return;
        }
        const vec3 worldPos = worldTransform.translation_;
        IRRender::SpriteRenderEntry entry{};
        entry.textureHandle_ = sprite.textureHandle_;
        entry.isoDepth_ = roundHalfUp(pos3DtoDistance(worldPos));
        entry.uvRect_ = sprite.uvRect_;
        entry.tintRgba_ = vec4(
            static_cast<float>(sprite.tint_.red_) / 255.0f,
            static_cast<float>(sprite.tint_.green_) / 255.0f,
            static_cast<float>(sprite.tint_.blue_) / 255.0f,
            static_cast<float>(sprite.tint_.alpha_) / 255.0f
        );
        const vec2 anchor = computeScreenAnchor(worldPos);
        const vec2 snappedAnchor = sprite.screenPixelSmooth_
                                       ? anchor
                                       : snapToGameGrid(anchor, gameGridOrigin_, scaleFactor_);
        const vec4 quad = quadScreenRect(
            snappedAnchor,
            sprite.size_,
            sprite.anchor_,
            scaleFactor_,
            IRPlatform::kGfx.screenYDirection_
        );
        entry.screenPos_ = vec2(quad.x, quad.y);
        entry.size_ = vec2(quad.z, quad.w);
        entries_.push_back(entry);
    }

    void beginTick() {
        entries_.clear();
        groups_.clear();
        // Mirror the framebuffer-to-screen blit so sprites that opt out of
        // `screenPixelSmooth_` land on the same game-pixel grid as the
        // trixel composite. One call per frame; the per-sprite snap is a
        // round/mul.
        const ivec2 scaleFactor = IRRender::getOutputScaleFactor();
        const ivec2 screenResidual = IRPrefab::Camera::screenResidual(
            IRRender::getEffectiveCameraIso(),
            IRRender::getCameraZoom(),
            scaleFactor
        );
        const vec2 viewport = vec2(IRRender::getViewport());
        gameGridOrigin_ = viewport * 0.5f + vec2(screenResidual);
        scaleFactor_ = vec2(scaleFactor);
    }

    void endTick() {
        if (entries_.empty()) {
            return;
        }
        std::sort(entries_.begin(), entries_.end(), entryLess);
        groups_ = buildGroups(entries_);
        uploadFrameData();
        bindPipeline();
        for (const Group &g : groups_) {
            auto *atlas = IRRender::getResource<IRRender::Texture2D>(g.textureHandle_);
            if (atlas == nullptr) {
                continue;
            }
            packGroupToScratch(g);
            instancesBuf_->subData(
                0,
                gpuScratch_.size() * sizeof(IRRender::GpuSpriteInstance),
                gpuScratch_.data()
            );
            atlas->bind(0);
            IRRender::device()->drawArraysInstanced(
                IRRender::DrawMode::TRIANGLES,
                0,
                6,
                static_cast<int>(g.count_)
            );
        }
        unbindPipeline();
    }

    static SystemId create() {
        IRRender::createNamedResource<IRRender::ShaderProgram>(
            "SpritesToScreenProgram",
            std::vector{
                IRRender::ShaderStage{
                    IRRender::kFileVertSpritesToScreen,
                    IRRender::ShaderType::VERTEX
                },
                IRRender::ShaderStage{
                    IRRender::kFileFragSpritesToScreen,
                    IRRender::ShaderType::FRAGMENT
                }
            }
        );
        IRRender::createNamedResource<IRRender::Buffer>(
            "SpritesToScreenFrameData",
            nullptr,
            sizeof(IRRender::FrameDataSpritesToScreen),
            IRRender::BUFFER_STORAGE_DYNAMIC,
            IRRender::BufferTarget::UNIFORM,
            IRRender::kBufferIndex_SpritesFrameData
        );
        IRRender::createNamedResource<IRRender::Buffer>(
            "SpritesToScreenInstances",
            nullptr,
            kMaxSprites * sizeof(IRRender::GpuSpriteInstance),
            IRRender::BUFFER_STORAGE_DYNAMIC,
            IRRender::BufferTarget::SHADER_STORAGE,
            IRRender::kBufferIndex_SpritesInstances
        );

        SystemId id = registerSystem<
            SPRITE_TO_SCREEN,
            IRComponents::C_Sprite,
            const IRComponents::C_WorldTransform>("SpritesToScreen");
        auto *sys = getSystemParams<System<SPRITE_TO_SCREEN>>(id);
        sys->frameDataBuf_ =
            IRRender::getNamedResource<IRRender::Buffer>("SpritesToScreenFrameData");
        sys->instancesBuf_ =
            IRRender::getNamedResource<IRRender::Buffer>("SpritesToScreenInstances");
        sys->program_ =
            IRRender::getNamedResource<IRRender::ShaderProgram>("SpritesToScreenProgram");
        sys->quadVao_ = IRRender::getNamedResource<IRRender::VAO>("QuadVAOArrays");
        sys->entries_.reserve(256);
        sys->gpuScratch_.reserve(256);
        return id;
    }

    /// Stable build-order rule used by the sort: equal-handle sprites
    /// stack from far to near; cross-handle ordering is by handle so the
    /// resulting per-handle runs are contiguous in the final entry list.
    static bool
    entryLess(const IRRender::SpriteRenderEntry &a, const IRRender::SpriteRenderEntry &b) {
        if (a.textureHandle_ != b.textureHandle_) {
            return a.textureHandle_ < b.textureHandle_;
        }
        return a.isoDepth_ > b.isoDepth_;
    }

    /// Walk a sorted entry vector and produce one Group per contiguous
    /// run of equal texture handles. Exposed for unit testing — the
    /// production path lives inside `endTick`.
    static std::vector<Group>
    buildGroups(const std::vector<IRRender::SpriteRenderEntry> &sortedEntries) {
        std::vector<Group> out;
        std::size_t runStart = 0;
        while (runStart < sortedEntries.size()) {
            std::size_t runEnd = runStart + 1;
            const IRRender::ResourceId tex = sortedEntries[runStart].textureHandle_;
            while (runEnd < sortedEntries.size() && sortedEntries[runEnd].textureHandle_ == tex) {
                ++runEnd;
            }
            out.push_back(Group{tex, runStart, runEnd - runStart});
            runStart = runEnd;
        }
        return out;
    }

    /// Sprite quad as `(x, y, w, h)` in viewport pixels, the
    /// `GpuSpriteInstance::screenPosSize_` layout. @p sizeGamePx is
    /// `C_Sprite::size_`: one game pixel covers @p outputScale viewport
    /// pixels per axis, and the two axes differ under a stretched fit. The
    /// anchor offset uses the scaled size, so @p anchorScreen stays on the
    /// quad's @p anchorUv point at every scale. @p screenYDirection adapts
    /// bottom-origin anchor Y to the backend's viewport direction.
    static vec4 quadScreenRect(
        vec2 anchorScreen, vec2 sizeGamePx, vec2 anchorUv, vec2 outputScale, float screenYDirection
    ) {
        const vec2 sizeScreen = sizeGamePx * outputScale;
        const float originAnchorY = screenYDirection > 0.0f ? 1.0f - anchorUv.y : anchorUv.y;
        const vec2 origin = anchorScreen - vec2(anchorUv.x, originAnchorY) * sizeScreen;
        return vec4(origin.x, origin.y, sizeScreen.x, sizeScreen.y);
    }

    /// Snaps @p anchor to the framebuffer's game-pixel grid (origin =
    /// @p gridOrigin, cell size = @p cellPx). The grid origin matches the
    /// trixel composite's screen-pixel residual so the snapped sprite sits
    /// on the same pixel as the world content under it.
    static vec2 snapToGameGrid(vec2 anchor, vec2 gridOrigin, vec2 cellPx) {
        const vec2 deltaCells = (anchor - gridOrigin) / cellPx;
        return gridOrigin + IRMath::floor(deltaCells + vec2(0.5f)) * cellPx;
    }

    /// Anchor-point screen position, before `quadScreenRect` offsets it to
    /// the quad origin. Sprites share the same iso → screen transform as the
    /// trixel composite: iso delta from the EFFECTIVE camera (the one the
    /// composite places world content with), scaled by the per-trixel step
    /// size, with the same X-flip that `pos3DtoPos2DScreen` encodes for
    /// world-space points. @p stepSize is the only zoom input, so the anchor
    /// follows the world at any zoom while the quad's size never sees the
    /// zoom at all.
    static vec2 screenAnchor(vec3 worldPos, vec2 viewport, vec2 cameraIso, vec2 stepSize) {
        const vec2 isoDelta = pos3DtoPos2DIso(worldPos) - cameraIso;
        const vec2 screenSign = vec2(-1.0f, IRPlatform::kGfx.screenYDirection_);
        return viewport * 0.5f + isoDelta * stepSize * screenSign;
    }

  private:
    static vec2 computeScreenAnchor(vec3 worldPos) {
        return screenAnchor(
            worldPos,
            vec2(IRRender::getViewport()),
            IRRender::getEffectiveCameraIso(),
            IRRender::getTriangleStepSizeScreen()
        );
    }

    void packGroupToScratch(const Group &g) {
        gpuScratch_.resize(g.count_);
        for (std::size_t i = 0; i < g.count_; ++i) {
            const IRRender::SpriteRenderEntry &e = entries_[g.firstEntry_ + i];
            gpuScratch_[i].screenPosSize_ =
                vec4(e.screenPos_.x, e.screenPos_.y, e.size_.x, e.size_.y);
            gpuScratch_[i].uvRect_ = e.uvRect_;
            gpuScratch_[i].tintRgba_ = e.tintRgba_;
        }
    }

    void uploadFrameData() {
        const ivec2 viewport = IRRender::getViewport();
        frameData_.projection_ = IRMath::ortho(
            0.0f,
            static_cast<float>(viewport.x),
            0.0f,
            static_cast<float>(viewport.y),
            -1.0f,
            100.0f
        );
        frameDataBuf_->subData(0, sizeof(IRRender::FrameDataSpritesToScreen), &frameData_);
    }

    void bindPipeline() {
        // Slots 27 and 25 are transient aliases whose earlier consumers finish before
        // SPRITE_TO_SCREEN. OpenGL has global binding state, so both resources must be
        // re-asserted immediately before drawing.
        frameDataBuf_->bindBase(
            IRRender::BufferTarget::UNIFORM,
            IRRender::kBufferIndex_SpritesFrameData
        );
        instancesBuf_->bindBase(
            IRRender::BufferTarget::SHADER_STORAGE,
            IRRender::kBufferIndex_SpritesInstances
        );
        program_->use();
        quadVao_->bind();
        IRRender::device()->setDepthTest(false);
        IRRender::device()->setDepthWrite(false);
        IRRender::device()->enableBlending();
    }

    static void unbindPipeline() {
        IRRender::device()->disableBlending();
        IRRender::device()->setDepthTest(true);
        IRRender::device()->setDepthWrite(true);
    }
};

} // namespace IRSystem

#endif /* SYSTEM_SPRITES_TO_SCREEN_H */
