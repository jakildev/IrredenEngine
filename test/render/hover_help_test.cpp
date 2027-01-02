#include <gtest/gtest.h>

#include <irreden/command/command_manager.hpp>
#include <irreden/entity/entity_manager.hpp>
#include <irreden/ir_command.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/presentation_probe.hpp>
#include <irreden/render/utf8.hpp>
#include <irreden/render/widget_actions.hpp>
#include <irreden/input/systems/system_entity_hover_detect.hpp>
#include <irreden/system/system_manager.hpp>

#include <optional>

namespace {

class HoverHelpTest : public testing::Test {
  protected:
    void SetUp() override {
        m_commandManager.emplace();
        IRPrefab::HoverHelp::ensureStateSingleton();
        const auto hoverSystem = IRSystem::registerSystem<
            IRSystem::ENTITY_HOVER_DETECT,
            IRSystem::C_EntityHoverDetectTag>("EntityHoverDetect");
        m_hoverDetect =
            IRSystem::getSystemParams<IRSystem::System<IRSystem::ENTITY_HOVER_DETECT>>(hoverSystem);
        ASSERT_NE(m_hoverDetect, nullptr);
    }

    void TearDown() override {
        m_commandManager.reset();
    }

    IREntity::EntityId widget(IRMath::ivec2 size, bool hovered, const char *help = nullptr) {
        const IREntity::EntityId entity = IREntity::createEntity(
            IRComponents::C_Widget{IRComponents::WidgetKind::BUTTON, size},
            IRComponents::C_HitBox2DGui{size}
        );
        IREntity::getComponent<IRComponents::C_HitBox2DGui>(entity).hovered_ = hovered;
        if (help != nullptr) {
            IRPrefab::HoverHelp::set(entity, help);
        }
        return entity;
    }

    // One frame of the strip, up to the draw: there is no GUI canvas here.
    static void tickStrip() {
        IRSystem::System<IRSystem::HOVER_HELP> system;
        system.help_ = &IRPrefab::HoverHelp::state();
        IREntity::forEachComponent<IRComponents::C_HoverHelp>(
            [&system](IREntity::EntityId &entity, IRComponents::C_HoverHelp &help) {
                const auto widget = IREntity::getComponentOptional<IRComponents::C_Widget>(entity);
                const auto hitbox =
                    IREntity::getComponentOptional<IRComponents::C_HitBox2DGui>(entity);
                if (widget && hitbox) {
                    system.tick(entity, help, **hitbox, **widget);
                }
            }
        );
        system.endTick();
    }

    IREntity::EntityManager m_entityManager;
    IRSystem::SystemManager m_systemManager;
    std::optional<IRCommand::CommandManager> m_commandManager;
    IRSystem::System<IRSystem::ENTITY_HOVER_DETECT> *m_hoverDetect = nullptr;
};

TEST_F(HoverHelpTest, SmallestDescribedHoveredWidgetWins) {
    const auto small = widget({20, 10}, true, "small");
    const auto large = widget({80, 30}, true, "large");
    IRSystem::System<IRSystem::HOVER_HELP> system;
    system.help_ = &IRPrefab::HoverHelp::state();
    system.tick(
        small,
        IREntity::getComponent<IRComponents::C_HoverHelp>(small),
        IREntity::getComponent<IRComponents::C_HitBox2DGui>(small),
        IREntity::getComponent<IRComponents::C_Widget>(small)
    );
    system.tick(
        large,
        IREntity::getComponent<IRComponents::C_HoverHelp>(large),
        IREntity::getComponent<IRComponents::C_HitBox2DGui>(large),
        IREntity::getComponent<IRComponents::C_Widget>(large)
    );
    EXPECT_EQ(system.resolveText(), "small");
}

TEST_F(HoverHelpTest, BoundActionDescriptionIsTheWidgetFallback) {
    const auto button = widget({20, 10}, true);
    IRCommand::ActionSpec spec;
    spec.id_ = "test.action";
    spec.description_ = "Action description";
    spec.invoke_ = [] {};
    ASSERT_TRUE(IRCommand::registerAction(std::move(spec)));
    IRPrefab::Widget::bindAction(button, "test.action");
    IRSystem::System<IRSystem::HOVER_HELP> system;
    system.help_ = &IRPrefab::HoverHelp::state();
    EXPECT_EQ(system.resolveText(), "Action description");
}

TEST_F(HoverHelpTest, SceneEntityUsesItsOwnSentenceThenSceneDefault) {
    const auto scene = IREntity::createEntity();
    IRPrefab::HoverHelp::set(scene, "Scene sentence");
    IRSystem::System<IRSystem::HOVER_HELP> system;
    system.help_ = &IRPrefab::HoverHelp::state();
    EXPECT_EQ(system.sceneText(scene), "Scene sentence");
    IRPrefab::HoverHelp::clear(scene);
    IRPrefab::HoverHelp::setSceneDefault("Scene default");
    EXPECT_EQ(system.sceneText(scene), "Scene default");
}

TEST_F(HoverHelpTest, UndescribedWidgetShadowsDescribedSceneEntity) {
    IRPrefab::Identity::state().title_ = "Fixture";
    widget({80, 30}, true);
    const auto scene = IREntity::createEntity();
    IRPrefab::HoverHelp::set(scene, "Scene sentence");
    m_hoverDetect->previousHoveredEntity_ = scene;
    IRSystem::System<IRSystem::HOVER_HELP> system;
    system.help_ = &IRPrefab::HoverHelp::state();

    EXPECT_EQ(system.resolveText(), "Fixture");
}

TEST_F(HoverHelpTest, UndescribedSceneEntityWithoutDefaultUsesIdleLine) {
    IRPrefab::Identity::state().title_ = "Fixture";
    m_hoverDetect->previousHoveredEntity_ = IREntity::createEntity();
    IRSystem::System<IRSystem::HOVER_HELP> system;
    system.help_ = &IRPrefab::HoverHelp::state();

    EXPECT_EQ(system.resolveText(), "Fixture");
}

TEST_F(HoverHelpTest, ClearRejectsUnknownEntity) {
    EXPECT_THROW(IRPrefab::HoverHelp::clear(IREntity::kNullEntity), std::runtime_error);
}

TEST_F(HoverHelpTest, ProbeTargetRejectsUnknownEntity) {
    EXPECT_THROW(IRPrefab::HoverHelp::setProbeTarget(123456), std::runtime_error);
}

TEST_F(HoverHelpTest, SceneSentenceWalksEightParents) {
    const auto root = IREntity::createEntity();
    IRPrefab::HoverHelp::set(root, "Ancestor sentence");
    IREntity::EntityId leaf = root;
    for (int i = 0; i < 8; ++i) {
        const auto child = IREntity::createEntity();
        IREntity::setParent(child, leaf);
        leaf = child;
    }
    IRSystem::System<IRSystem::HOVER_HELP> system;
    system.help_ = &IRPrefab::HoverHelp::state();
    EXPECT_EQ(system.sceneText(leaf), "Ancestor sentence");
}

TEST_F(HoverHelpTest, IdleLineIncludesRegisteredHelpKey) {
    IRPrefab::Identity::state().title_ = "Fixture";
    IRPrefab::HelpOverlay::registerToggleCommand();
    IRSystem::System<IRSystem::HOVER_HELP> system;
    system.help_ = &IRPrefab::HoverHelp::state();
    EXPECT_EQ(system.idleLine(), "Fixture | F1 help");
    EXPECT_TRUE(IRPrefab::Presentation::detail::idleLineHasHelpKey(system.idleLine()));
    IRPrefab::HoverHelp::setIdleHint("Drag to look");
    EXPECT_EQ(system.idleLine(), "Fixture | F1 help | Drag to look");
}

TEST_F(HoverHelpTest, ProbeAimsAtTheCentreOfAWidgetsGuiRect) {
    const auto button = widget({20, 10}, false, "button");
    IREntity::setComponent(button, IRComponents::C_GuiPosition{IRMath::ivec2(100, 40)});
    const auto aim = IRPrefab::Presentation::detail::widgetAimPoint(button);
    ASSERT_TRUE(aim.has_value());
    EXPECT_EQ(*aim, IRMath::vec2(110.0f, 45.0f));

    const auto scene = IREntity::createEntity();
    EXPECT_FALSE(IRPrefab::Presentation::detail::widgetAimPoint(scene).has_value());
}

TEST_F(HoverHelpTest, ProbeSkipsWidgetsTheStripWouldNotRead) {
    const auto hidden = widget({20, 10}, false, "hidden");
    IREntity::getComponent<IRComponents::C_Widget>(hidden).visible_ = false;
    const auto disabled = widget({20, 10}, false, "disabled");
    IREntity::getComponent<IRComponents::C_Widget>(disabled).disabled_ = true;
    const auto unhittable = widget({20, 10}, false, "unhittable");
    IREntity::getComponent<IRComponents::C_HitBox2DGui>(unhittable).enabled_ = false;
    const auto visible = widget({20, 10}, false, "visible");

    EXPECT_EQ(IRPrefab::Presentation::detail::chooseHoverTarget(), visible);
}

TEST_F(HoverHelpTest, ProbeUsesANamedTargetAsNamed) {
    const auto hidden = widget({20, 10}, false, "hidden");
    IREntity::getComponent<IRComponents::C_Widget>(hidden).visible_ = false;
    widget({20, 10}, false, "visible");
    IRPrefab::HoverHelp::setProbeTarget(hidden);

    EXPECT_EQ(IRPrefab::Presentation::detail::chooseHoverTarget(), hidden);
}

TEST_F(HoverHelpTest, ProbeFailsANamedTargetItCannotReadInsteadOfFallingBack) {
    namespace Probe = IRPrefab::Presentation::detail;
    IRPrefab::Settings::registerBool(
        "DESCRIBED",
        [] { return false; },
        [](bool) {},
        "Creation row"
    );
    const auto expectNothingToHover = [](const Probe::ProbeState &state) {
        EXPECT_EQ(state.hoverSubject_, Probe::HoverSubject::NONE);
        EXPECT_EQ(state.hoverRow_, -1);
        EXPECT_TRUE(state.expectedHoverText_.empty());
    };

    const auto undescribed = widget({20, 10}, false);
    IRPrefab::HoverHelp::setProbeTarget(undescribed);
    Probe::ProbeState withRow;
    Probe::selectHoverTarget(withRow);
    Probe::resolveHoverSubject(withRow);
    expectNothingToHover(withRow);

    IRPrefab::HoverHelp::setSceneDefault("Scene default");
    Probe::ProbeState withSceneDefault;
    Probe::selectHoverTarget(withSceneDefault);
    Probe::resolveHoverSubject(withSceneDefault);
    expectNothingToHover(withSceneDefault);

    const auto described = widget({20, 10}, false, "described");
    IRPrefab::HoverHelp::setProbeTarget(described);
    Probe::ProbeState destroyedBeforeAim;
    Probe::selectHoverTarget(destroyedBeforeAim);
    IREntity::destroyEntity(described);
    m_entityManager.destroyMarkedEntities();
    ASSERT_FALSE(IREntity::entityExists(described));
    Probe::resolveHoverSubject(destroyedBeforeAim);
    expectNothingToHover(destroyedBeforeAim);
}

TEST_F(HoverHelpTest, ProbeRequiresTheNamedTargetToSupplyTheSentence) {
    namespace Probe = IRPrefab::Presentation::detail;
    // Both widgets are under the pointer and carry the same sentence, but the
    // strip reads only the enabled one.
    const auto disabled = widget({20, 10}, true, "Save the file.");
    IREntity::getComponent<IRComponents::C_Widget>(disabled).disabled_ = true;
    const auto enabled = widget({20, 10}, true, "Save the file.");

    const auto probePasses = [this](IREntity::EntityId named) {
        IRPrefab::HoverHelp::setProbeTarget(named);
        Probe::ProbeState state;
        Probe::selectHoverTarget(state);
        Probe::resolveHoverSubject(state);
        tickStrip();
        EXPECT_EQ(IRPrefab::HoverHelp::currentText(), "Save the file.");
        return Probe::hoverShowsHelp(state);
    };
    EXPECT_FALSE(probePasses(disabled));
    EXPECT_TRUE(probePasses(enabled));
    EXPECT_EQ(IRPrefab::HoverHelp::currentSource(), enabled);
    EXPECT_TRUE(probePasses(IREntity::kNullEntity));
}

TEST_F(HoverHelpTest, ProbeRequiresTheNamedSceneEntityToSupplyTheSentence) {
    namespace Probe = IRPrefab::Presentation::detail;
    const auto named = IREntity::createEntity();
    IRPrefab::HoverHelp::set(named, "Arena wall");
    const auto twin = IREntity::createEntity();
    IRPrefab::HoverHelp::set(twin, "Arena wall");
    const auto childOfNamed = IREntity::createEntity();
    IREntity::setParent(childOfNamed, named);

    IRPrefab::HoverHelp::setProbeTarget(named);
    Probe::ProbeState state;
    Probe::selectHoverTarget(state);
    Probe::resolveHoverSubject(state);

    m_hoverDetect->previousHoveredEntity_ = twin;
    tickStrip();
    EXPECT_EQ(IRPrefab::HoverHelp::currentText(), "Arena wall");
    EXPECT_FALSE(Probe::hoverShowsHelp(state));

    m_hoverDetect->previousHoveredEntity_ = childOfNamed;
    tickStrip();
    EXPECT_TRUE(Probe::hoverShowsHelp(state));
}

TEST_F(HoverHelpTest, ProbeFallsBackWhenNoTargetIsNamed) {
    namespace Probe = IRPrefab::Presentation::detail;
    IRPrefab::Settings::registerBool(
        "DESCRIBED",
        [] { return false; },
        [](bool) {},
        "Creation row"
    );
    Probe::ProbeState withRow;
    Probe::selectHoverTarget(withRow);
    Probe::resolveHoverSubject(withRow);
    EXPECT_EQ(withRow.hoverSubject_, Probe::HoverSubject::SETTINGS_ROW);
    EXPECT_EQ(withRow.hoverRow_, 0);
    EXPECT_EQ(withRow.expectedHoverText_, "Creation row");

    Probe::ProbeState withoutMenu;
    withoutMenu.settingsExpected_ = false;
    Probe::selectHoverTarget(withoutMenu);
    Probe::resolveHoverSubject(withoutMenu);
    EXPECT_EQ(withoutMenu.hoverSubject_, Probe::HoverSubject::NONE);
    EXPECT_TRUE(withoutMenu.expectedHoverText_.empty());

    IRPrefab::HoverHelp::setSceneDefault("Scene default");
    Probe::ProbeState withSceneDefault;
    Probe::selectHoverTarget(withSceneDefault);
    Probe::resolveHoverSubject(withSceneDefault);
    EXPECT_EQ(withSceneDefault.hoverSubject_, Probe::HoverSubject::SCENE_DEFAULT);
    EXPECT_EQ(withSceneDefault.expectedHoverText_, "Scene default");
}

TEST_F(HoverHelpTest, ProbeRequiresTheSettingsRowToExist) {
    namespace Probe = IRPrefab::Presentation::detail;
    IRPrefab::Identity::state().title_ = "Fixture";
    IRPrefab::Settings::registerBool("DESCRIBED", [] { return false; }, [](bool) {}, "Fixture");
    Probe::ProbeState state;
    Probe::selectHoverTarget(state);
    Probe::resolveHoverSubject(state);
    ASSERT_EQ(state.hoverSubject_, Probe::HoverSubject::SETTINGS_ROW);

    // The menu never opened, and the idle line reads the same as the row's help.
    state.requiredSource_ = IRPrefab::SettingsMenu::rowWidget(state.hoverRow_);
    ASSERT_EQ(state.requiredSource_, IREntity::kNullEntity);
    tickStrip();
    EXPECT_EQ(IRPrefab::HoverHelp::currentText(), "Fixture");
    EXPECT_FALSE(Probe::hoverShowsHelp(state));

    state.requiredSource_ = widget({20, 10}, true, "Fixture");
    tickStrip();
    EXPECT_TRUE(Probe::hoverShowsHelp(state));
}

TEST_F(HoverHelpTest, ProbeSettingsRowSkipsTheTextScaleRow) {
    std::vector<IRComponents::SettingEntry> settings(3);
    settings[0].name_ = IRPrefab::Text::kTextScaleSettingName;
    settings[0].description_ = "Engine row";
    settings[1].name_ = "UNDESCRIBED";
    settings[2].name_ = "DESCRIBED";
    settings[2].description_ = "Creation row";
    EXPECT_EQ(IRPrefab::Presentation::detail::firstCreationDescribedRow(settings), 2);

    settings.pop_back();
    EXPECT_EQ(IRPrefab::Presentation::detail::firstCreationDescribedRow(settings), -1);
}

TEST_F(HoverHelpTest, OverwideTextIsCutWithEllipsis) {
    IRSystem::System<IRSystem::HOVER_HELP> system;
    const std::string fitted = system.fittedText("A sentence that cannot fit", 20);
    EXPECT_NE(fitted, "A sentence that cannot fit");
    EXPECT_TRUE(fitted.ends_with("..."));
}

TEST_F(HoverHelpTest, CutoffPreservesUtf8CodePoints) {
    IRSystem::System<IRSystem::HOVER_HELP> system;
    for (int width = 20; width < 100; ++width) {
        const std::string fitted = system.fittedText("éééééééé", width);
        for (std::size_t index = 0; index < fitted.size();) {
            EXPECT_NE(IRRender::decodeUtf8(fitted, index), U'\xFFFD') << "width=" << width;
        }
    }
}

// The overlay keeps its built text until an input changes, so rows published
// while it is open must force a build, and the same rows must not.
TEST(HelpOverlayTest, PublishedMouseRowsForceOneRebuild) {
    using Overlay = IRSystem::System<IRSystem::HELP_OVERLAY>;
    Overlay overlay;
    overlay.cachedGeneration_ = 7;
    IRComponents::C_HelpOverlayState state;
    state.mouseRows_ = {{"RIGHT DRAG", "ORBIT CAMERA"}};
    state.mouseRowsRevision_ = 1;

    overlay.tick(state);
    EXPECT_TRUE(overlay.mouseRows_.empty());
    EXPECT_EQ(overlay.cachedGeneration_, 7u);

    state.visible_ = true;
    overlay.tick(state);
    ASSERT_EQ(overlay.mouseRows_.size(), 1u);
    EXPECT_EQ(overlay.mouseRows_[0].binding_, "RIGHT DRAG");
    EXPECT_EQ(overlay.cachedGeneration_, Overlay::kUnbuiltGeneration);

    overlay.cachedGeneration_ = 7;
    overlay.tick(state);
    EXPECT_EQ(overlay.cachedGeneration_, 7u);
}

} // namespace
