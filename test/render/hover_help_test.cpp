#include <gtest/gtest.h>

#include <irreden/command/command_manager.hpp>
#include <irreden/entity/entity_manager.hpp>
#include <irreden/ir_command.hpp>
#include <irreden/render/components/component_widget.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/widget_actions.hpp>

#include <optional>

namespace {

class HoverHelpTest : public testing::Test {
  protected:
    void SetUp() override {
        m_commandManager.emplace();
        IRPrefab::HoverHelp::ensureStateSingleton();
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

    IREntity::EntityManager m_entityManager;
    std::optional<IRCommand::CommandManager> m_commandManager;
};

TEST_F(HoverHelpTest, SmallestDescribedHoveredWidgetWins) {
    const auto large = widget({80, 30}, true, "large");
    const auto small = widget({20, 10}, true, "small");
    IRSystem::System<IRSystem::HOVER_HELP> system;
    system.help_ = &IRPrefab::HoverHelp::state();
    system.tick(
        large,
        IREntity::getComponent<IRComponents::C_HoverHelp>(large),
        IREntity::getComponent<IRComponents::C_HitBox2DGui>(large),
        IREntity::getComponent<IRComponents::C_Widget>(large)
    );
    system.tick(
        small,
        IREntity::getComponent<IRComponents::C_HoverHelp>(small),
        IREntity::getComponent<IRComponents::C_HitBox2DGui>(small),
        IREntity::getComponent<IRComponents::C_Widget>(small)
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

TEST_F(HoverHelpTest, IdleLineStartsWithCreationTitle) {
    IRPrefab::Identity::state().title_ = "Fixture";
    IRSystem::System<IRSystem::HOVER_HELP> system;
    system.help_ = &IRPrefab::HoverHelp::state();
    EXPECT_EQ(system.idleLine(), "Fixture");
}

TEST_F(HoverHelpTest, OverwideTextIsCutWithEllipsis) {
    IRSystem::System<IRSystem::HOVER_HELP> system;
    const std::string fitted = system.fittedText("A sentence that cannot fit", 20);
    EXPECT_NE(fitted, "A sentence that cannot fit");
    EXPECT_TRUE(fitted.ends_with("..."));
}

} // namespace
