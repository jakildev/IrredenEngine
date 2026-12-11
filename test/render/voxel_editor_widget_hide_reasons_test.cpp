#include "../../creations/editors/voxel_editor/widget_hide_reasons.hpp"

#include <gtest/gtest.h>
#include <irreden/entity/entity_manager.hpp>

namespace {
using namespace IRVoxelEditor;

IREntity::EntityId makeWidget(bool visible = true, bool disabled = false) {
    const auto widget = IRPrefab::Widget::makePanel({0, 0}, {10, 10});
    IRPrefab::Widget::setVisible(widget, visible);
    IRPrefab::Widget::setDisabled(widget, disabled);
    return widget;
}

void addReason(
    WidgetHideReasons &reasons, IREntity::EntityId widget, HideReason reason, bool disable = false
) {
    reasons.add(widget, IREntity::getComponent<IRComponents::C_Widget>(widget), reason, disable);
}

TEST(VoxelEditorWidgetHideReasons, OverlappingReasonsRestoreInEitherOrder) {
    IREntity::EntityManager entities;
    WidgetHideReasons reasons;

    const auto first = makeWidget();
    addReason(reasons, first, HideReason::HELP_OVERLAY);
    addReason(reasons, first, HideReason::ACTIONS_WINDOW);
    reasons.remove(first, HideReason::HELP_OVERLAY);
    EXPECT_FALSE(IRPrefab::Widget::isVisible(first));
    reasons.remove(first, HideReason::ACTIONS_WINDOW);
    EXPECT_TRUE(IRPrefab::Widget::isVisible(first));

    const auto second = makeWidget();
    addReason(reasons, second, HideReason::HELP_OVERLAY);
    addReason(reasons, second, HideReason::ACTIONS_WINDOW);
    reasons.remove(second, HideReason::ACTIONS_WINDOW);
    EXPECT_FALSE(IRPrefab::Widget::isVisible(second));
    reasons.remove(second, HideReason::HELP_OVERLAY);
    EXPECT_TRUE(IRPrefab::Widget::isVisible(second));
}

TEST(VoxelEditorWidgetHideReasons, HiddenBaseStaysHidden) {
    IREntity::EntityManager entities;
    WidgetHideReasons reasons;
    const auto widget = makeWidget(false);

    addReason(reasons, widget, HideReason::HELP_OVERLAY);
    addReason(reasons, widget, HideReason::ACTIONS_WINDOW);
    reasons.removeEverywhere(HideReason::HELP_OVERLAY);
    reasons.removeEverywhere(HideReason::ACTIONS_WINDOW);

    EXPECT_FALSE(IRPrefab::Widget::isVisible(widget));
}

TEST(VoxelEditorWidgetHideReasons, DisablingReasonRestoresDisabledBase) {
    IREntity::EntityManager entities;
    WidgetHideReasons reasons;
    const auto enabled = makeWidget();
    const auto disabled = makeWidget(true, true);

    addReason(reasons, enabled, HideReason::HELP_OVERLAY);
    EXPECT_FALSE(IREntity::getComponent<IRComponents::C_Widget>(enabled).disabled_);
    addReason(reasons, enabled, HideReason::DOCUMENT_MODAL, true);
    EXPECT_TRUE(IREntity::getComponent<IRComponents::C_Widget>(enabled).disabled_);
    reasons.remove(enabled, HideReason::DOCUMENT_MODAL);
    EXPECT_FALSE(IREntity::getComponent<IRComponents::C_Widget>(enabled).disabled_);
    reasons.remove(enabled, HideReason::HELP_OVERLAY);

    addReason(reasons, disabled, HideReason::DOCUMENT_MODAL, true);
    reasons.remove(disabled, HideReason::DOCUMENT_MODAL);
    EXPECT_TRUE(IREntity::getComponent<IRComponents::C_Widget>(disabled).disabled_);
}

TEST(VoxelEditorWidgetHideReasons, RemoveEverywherePreservesOtherReasons) {
    IREntity::EntityManager entities;
    WidgetHideReasons reasons;
    const auto overlap = makeWidget();
    const auto onlyHelp = makeWidget();

    addReason(reasons, overlap, HideReason::HELP_OVERLAY);
    addReason(reasons, overlap, HideReason::ACTIONS_WINDOW);
    addReason(reasons, onlyHelp, HideReason::HELP_OVERLAY);
    reasons.removeEverywhere(HideReason::HELP_OVERLAY);

    EXPECT_FALSE(IRPrefab::Widget::isVisible(overlap));
    EXPECT_TRUE(IRPrefab::Widget::isVisible(onlyHelp));
    reasons.removeEverywhere(HideReason::ACTIONS_WINDOW);
    EXPECT_TRUE(IRPrefab::Widget::isVisible(overlap));
}

TEST(VoxelEditorWidgetHideReasons, DestroyedWidgetRecordIsDropped) {
    IREntity::EntityManager entities;
    WidgetHideReasons reasons;
    auto widget = makeWidget();
    addReason(reasons, widget, HideReason::HELP_OVERLAY);

    IREntity::destroyEntity(widget);
    entities.destroyMarkedEntities();
    reasons.remove(widget, HideReason::HELP_OVERLAY);

    EXPECT_EQ(reasons.size(), 0u);
}

} // namespace
