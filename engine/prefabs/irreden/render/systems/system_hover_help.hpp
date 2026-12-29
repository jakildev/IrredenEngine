#ifndef SYSTEM_HOVER_HELP_H
#define SYSTEM_HOVER_HELP_H

#include <irreden/ir_args.hpp>
#include <irreden/ir_command.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_system.hpp>

#include <irreden/input/components/component_hitbox_2d_gui.hpp>
#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/common/identity.hpp>
#include <irreden/render/components/component_hover_help.hpp>
#include <irreden/render/components/component_hover_help_state.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/components/component_widget_action.hpp>
#include <irreden/render/help_overlay_state.hpp>
#include <irreden/render/hover_help_state.hpp>
#include <irreden/render/text.hpp>
#include <irreden/render/trixel_rect.hpp>
#include <irreden/render/widget_theme.hpp>
#include <irreden/render/widgets.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace IRSystem {

inline constexpr int kHoverHelpStripHeightPx = 20;
inline constexpr int kHoverHelpTextInsetPx = 4;

template <> struct System<HOVER_HELP> {
    IREntity::EntityId smallestWidget_ = IREntity::kNullEntity;
    std::uint64_t smallestArea_ = 0;
    IRPrefab::Widget::WidgetTheme theme_;
    IRPrefab::Text::TextSpec textSpec_;
    IRComponents::C_TriangleCanvasTextures *canvas_ = nullptr;
    IRComponents::C_ScreenTextQueue *screenQueue_ = nullptr;
    IRComponents::C_HoverHelpState *help_ = nullptr;
    IRRender::RectFillScratch scratch_;

    void beginTick() {
        smallestWidget_ = IREntity::kNullEntity;
        smallestArea_ = 0;
        theme_ = IRPrefab::Widget::defaultTheme();
        textSpec_ = IRPrefab::Widget::detail::resolveThemeText(theme_);
        help_ = &IRPrefab::HoverHelp::state();
        screenQueue_ = &IRPrefab::Text::screenQueue();
        const IREntity::EntityId guiCanvas = IRRender::getCanvas("gui");
        canvas_ = guiCanvas == IREntity::kNullEntity
                      ? nullptr
                      : &IREntity::getComponent<IRComponents::C_TriangleCanvasTextures>(guiCanvas);
    }

    // Whether the strip can read this widget once the pointer is over it.
    static bool
    readable(const IRComponents::C_HitBox2DGui &hitbox, const IRComponents::C_Widget &widget) {
        return hitbox.enabled_ && widget.visible_ && !widget.disabled_;
    }

    void tick(
        IREntity::EntityId entity,
        const IRComponents::C_HoverHelp &,
        const IRComponents::C_HitBox2DGui &hitbox,
        const IRComponents::C_Widget &widget
    ) {
        if (!hitbox.hovered_ || !readable(hitbox, widget)) {
            return;
        }
        const auto area =
            static_cast<std::uint64_t>(hitbox.size_.x) * static_cast<std::uint64_t>(hitbox.size_.y);
        if (smallestWidget_ == IREntity::kNullEntity || area < smallestArea_) {
            smallestWidget_ = entity;
            smallestArea_ = area;
        }
    }

    void endTick() {
        auto &help = *help_;
        ResolvedHelp resolved = resolve();
        help.currentText_ = std::move(resolved.text_);
        help.currentSource_ = resolved.source_;
        help.stripRect_ = IRMath::ivec4(0);
        if (!stripVisible(help) || help.currentText_.empty() || canvas_ == nullptr) {
            return;
        }

        const int width = canvas_->size_.x / 2;
        const IRMath::ivec2 pos{0, IRMath::max(0, canvas_->size_.y - kHoverHelpStripHeightPx)};
        const IRMath::ivec2 size{width, IRMath::min(kHoverHelpStripHeightPx, canvas_->size_.y)};
        help.stripRect_ = IRMath::ivec4(pos.x, pos.y, size.x, size.y);
        IRRender::fillRect(
            *canvas_,
            pos,
            size,
            theme_.panelBackground_,
            IRRender::kWidgetBackgroundDistance,
            scratch_
        );
        IRPrefab::Text::hideUnder(*screenQueue_, {pos, size}, theme_.panelBackground_.alpha_);
        IRPrefab::Text::queue(
            fittedText(help.currentText_, IRMath::max(0, width - 2 * kHoverHelpTextInsetPx)),
            pos + IRMath::ivec2(kHoverHelpTextInsetPx, kHoverHelpTextInsetPx),
            textSpec_,
            theme_.textIdle_
        );
    }

    static SystemId create() {
        IRPrefab::HoverHelp::ensureStateSingleton();
        if (IREntity::singletonOrNull<IRComponents::C_GuiHoverState>() == nullptr) {
            IRPrefab::Widget::makeGuiHoverState();
        }
        IRPrefab::Widget::ensureThemeSingleton();
        IRPrefab::Text::screenQueue();
        return registerSystem<
            HOVER_HELP,
            IRComponents::C_HoverHelp,
            IRComponents::C_HitBox2DGui,
            IRComponents::C_Widget>("HoverHelp");
    }

    std::string resolveText() const {
        return resolve().text_;
    }

    std::string_view sceneText(IREntity::EntityId scene) const {
        return sceneSourceText(sceneSource(scene));
    }

    std::string idleLine() const {
        return idleText();
    }

    std::string fittedText(std::string_view value, int width) const {
        if (IRPrefab::Text::measure(value, textSpec_).size_.x <= width) {
            return std::string{value};
        }
        constexpr std::string_view kEllipsis = "...";
        const int prefixWidth =
            IRMath::max(0, width - IRPrefab::Text::measure(kEllipsis, textSpec_).size_.x);
        std::string_view fitted = value;
        while (!fitted.empty() &&
               IRPrefab::Text::measure(fitted, textSpec_).size_.x > prefixWidth) {
            unsigned char removed = 0;
            do {
                removed = static_cast<unsigned char>(fitted.back());
                fitted.remove_suffix(1);
            } while (!fitted.empty() && (removed & 0xC0U) == 0x80U);
        }
        return std::string{fitted} + std::string{kEllipsis};
    }

  private:
    // A strip sentence and the entity it belongs to, if any.
    struct ResolvedHelp {
        std::string text_;
        IREntity::EntityId source_ = IREntity::kNullEntity;
    };

    ResolvedHelp resolve() const {
        if (smallestWidget_ != IREntity::kNullEntity) {
            return {std::string{entityText(smallestWidget_)}, smallestWidget_};
        }

        const IREntity::EntityId topWidget = IRPrefab::Widget::topmostHoveredWidget();
        if (topWidget != IREntity::kNullEntity) {
            const auto action =
                IREntity::getComponentOptional<IRComponents::C_WidgetAction>(topWidget);
            if (action) {
                const auto info = IRCommand::actions().findAction((*action)->actionId_);
                if (info && !info->description_.empty()) {
                    return {info->description_, topWidget};
                }
            }
            return {idleText()};
        }

        const IREntity::EntityId scene = hoveredSceneEntity();
        if (scene != IREntity::kNullEntity) {
            const IREntity::EntityId source = sceneSource(scene);
            const std::string_view text = sceneSourceText(source);
            if (!text.empty()) {
                return {std::string{text}, source};
            }
        }
        return {idleText()};
    }

    // The nearest entity with help, from `scene` up its parents, else null.
    IREntity::EntityId sceneSource(IREntity::EntityId scene) const {
        for (int depth = 0; depth <= 8 && scene != IREntity::kNullEntity; ++depth) {
            if (!entityText(scene).empty()) {
                return scene;
            }
            scene = IREntity::getParentEntityFromArchetype(
                IREntity::getEntityManager().getEntityArchetype(scene)
            );
        }
        return IREntity::kNullEntity;
    }

    std::string_view sceneSourceText(IREntity::EntityId source) const {
        return source == IREntity::kNullEntity ? std::string_view{help_->sceneDefault_}
                                               : entityText(source);
    }

    static bool stripVisible(const IRComponents::C_HoverHelpState &help) {
        const bool visible = help.stripOverride_.value_or(!IREngine::args().isScriptedRun());
        return visible && !IRPrefab::HelpOverlay::isVisible();
    }

    std::string_view entityText(IREntity::EntityId entity) const {
        if (entity == IREntity::kNullEntity || !IREntity::entityExists(entity)) {
            return {};
        }
        const auto component = IREntity::getComponentOptional<IRComponents::C_HoverHelp>(entity);
        if (!component || (*component)->textId_ >= help_->texts_.size()) {
            return {};
        }
        return help_->texts_[(*component)->textId_];
    }

    static IREntity::EntityId hoveredSceneEntity() {
        const SystemId hoverSystem = IRSystem::findSystem(IRSystem::ENTITY_HOVER_DETECT);
        if (hoverSystem != kNullSystemId) {
            const auto *hover =
                IRSystem::getSystemParams<IRSystem::System<IRSystem::ENTITY_HOVER_DETECT>>(
                    hoverSystem
                );
            return hover == nullptr ? IREntity::kNullEntity : hover->hoveredEntity();
        }
        return IRRender::getEntityIdAtMouseTrixel();
    }

    std::string idleText() const {
        std::string value{IRPrefab::Identity::title()};
        const std::string helpName = IRCommand::commandNameToString(IRCommand::TOGGLE_HELP_OVERLAY);
        for (const IRCommand::CommandRegistration &registration :
             IRCommand::getCommandManager().getCommandRegistrations()) {
            if (registration.name == helpName) {
                if (!value.empty()) {
                    value += IRPrefab::HoverHelp::kIdleSeparator;
                }
                value += IRCommand::keyButtonToString(registration.button) + " help";
                break;
            }
        }
        const std::string &hint = help_->idleHint_;
        if (!hint.empty()) {
            if (!value.empty()) {
                value += IRPrefab::HoverHelp::kIdleSeparator;
            }
            value += hint;
        }
        return value;
    }
};

} // namespace IRSystem

#endif /* SYSTEM_HOVER_HELP_H */
