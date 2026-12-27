#ifndef SPRITE_DEMO_SPRITE_HIT_BOXES_H
#define SPRITE_DEMO_SPRITE_HIT_BOXES_H

// Pointer hit boxes that cover each sprite as SPRITE_TO_SCREEN draws it. A
// sprite keeps its size in game pixels at every zoom and hangs from its anchor,
// so a world-centred C_HitBox2D cannot cover it: the boxes are placed in screen
// space each INPUT tick, ahead of HITBOX_MOUSE_TEST.

#include <irreden/ir_entity.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/entity/components/component_world_transform.hpp>
#include <irreden/input/components/component_hitbox_2d.hpp>
#include <irreden/render/camera.hpp>
#include <irreden/render/components/component_sprite.hpp>
#include <irreden/render/components/component_sprite_animation.hpp>
#include <irreden/render/composite_depth.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/systems/system_sprites_to_screen.hpp>

#include <memory>
#include <utility>
#include <vector>

namespace IRSpriteDemoCreation {

/// Game pixels under a sprite's quad that still count as the sprite, so a
/// pointer aimed at the entity's own world position lands inside the box.
inline constexpr float kAnchorReachPx = 2.0f;

/// Gives every sprite a hit box of its frame size and aims the help probe at
/// the looping one. Call once, after the script has created the sprites.
inline void attachSpriteHitBoxes() {
    std::vector<std::pair<IREntity::EntityId, IRMath::vec2>> sprites;
    IREntity::forEachComponent<IRComponents::C_Sprite>(
        [&sprites](IREntity::EntityId &entity, IRComponents::C_Sprite &sprite) {
            sprites.emplace_back(entity, sprite.size_);
        }
    );
    for (const auto &[entity, size] : sprites) {
        IRComponents::C_HitBox2D hitBox{size.x, size.y + kAnchorReachPx};
        hitBox.padding_ = 0.0f;
        hitBox.screenSpaceCenter_ = true;
        IREntity::setComponent(entity, hitBox);

        const auto animation =
            IREntity::getComponentOptional<IRComponents::C_SpriteAnimation>(entity);
        if (animation && (*animation)->animationIndex_ >= 0 &&
            (*animation)->loopMode_ == IRComponents::SpriteLoopMode::LOOP) {
            IRPrefab::HoverHelp::setProbeTarget(entity);
        }
    }
}

/// The frame terms SPRITE_TO_SCREEN places its quads with.
struct SpritePlacementFrame {
    IRMath::vec2 viewport_{};
    IRMath::vec2 cameraIso_{};
    IRMath::vec2 stepSize_{};
    IRMath::vec2 outputScale_{1.0f};
    IRMath::vec2 gameGridOrigin_{};
    /// Viewport pixel, top-down, that the cursor reads as (0, 0).
    IRMath::vec2 cursorOrigin_{};
    float visualYaw_ = 0.0f;
    int effectiveSubdivisions_ = 1;
};

inline IRSystem::SystemId createSpriteHitBoxPlacementSystem() {
    using Sprites = IRSystem::System<IRSystem::SPRITE_TO_SCREEN>;
    auto frame = std::make_shared<SpritePlacementFrame>();
    return IRSystem::createSystem<
        IRComponents::C_HitBox2D,
        const IRComponents::C_Sprite,
        const IRComponents::C_WorldTransform>(
        "SpriteHitBoxPlacement",
        [frame](
            IRComponents::C_HitBox2D &hitBox,
            const IRComponents::C_Sprite &sprite,
            const IRComponents::C_WorldTransform &worldTransform
        ) {
            IRMath::vec2 anchor = Sprites::screenAnchor(
                worldTransform.translation_,
                frame->viewport_,
                frame->cameraIso_,
                frame->stepSize_
            );
            if (!sprite.screenPixelSmooth_) {
                anchor =
                    Sprites::snapToGameGrid(anchor, frame->gameGridOrigin_, frame->outputScale_);
            }
            const float yDirection = IRPlatform::kGfx.screenYDirection_;
            const IRMath::vec4 quad = Sprites::quadScreenRect(
                anchor,
                sprite.size_,
                sprite.anchor_,
                frame->outputScale_,
                yDirection
            );
            const float top = yDirection > 0.0f ? quad.y : frame->viewport_.y - quad.y - quad.w;
            const IRMath::vec2 center(quad.x + quad.z * 0.5f, top + quad.w * 0.5f);
            hitBox.centerScreen_ = (center - frame->cursorOrigin_) / frame->outputScale_ +
                                   IRMath::vec2(0.0f, kAnchorReachPx * 0.5f);
            hitBox.screenSpacePlaced_ = true;
            hitBox.isoDepth_ = IRRender::pickIsoDepthForWorldPosition(
                worldTransform.translation_,
                frame->visualYaw_,
                frame->effectiveSubdivisions_
            );
        },
        [frame]() {
            const IRMath::ivec2 outputScale = IRRender::getOutputScaleFactor();
            frame->viewport_ = IRMath::vec2(IRRender::getViewport());
            frame->cameraIso_ = IRRender::getEffectiveCameraIso();
            frame->stepSize_ = IRRender::getTriangleStepSizeScreen();
            frame->outputScale_ = IRMath::vec2(outputScale);
            frame->gameGridOrigin_ = frame->viewport_ * 0.5f + IRMath::vec2(
                                                                   IRPrefab::Camera::screenResidual(
                                                                       frame->cameraIso_,
                                                                       IRRender::getCameraZoom(),
                                                                       outputScale
                                                                   )
                                                               );
            frame->cursorOrigin_ =
                IRRender::windowPointsToFramebufferPx(IRInput::getMousePosition()) -
                IRRender::getMousePositionOutputView();
            frame->visualYaw_ = IRPrefab::Camera::getYaw();
            frame->effectiveSubdivisions_ =
                IRMath::max(IRRender::getVoxelRenderEffectiveSubdivisions(), 1);
        }
    );
}

} // namespace IRSpriteDemoCreation

#endif /* SPRITE_DEMO_SPRITE_HIT_BOXES_H */
