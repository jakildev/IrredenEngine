#include "document.hpp"

#include "../panels/panel_dependencies.hpp"
#include "../tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

unsigned workspaceMembership(const EditorState &editor, ivec2 pos) {
    const auto inside = [pos](ivec2 origin, ivec2 size) {
        return guiPointInRect(vec2(pos), origin, size);
    };
    constexpr unsigned sculpt = workspaceMask(Workspace::SCULPT);
    constexpr unsigned assemble = workspaceMask(Workspace::ASSEMBLE);
    constexpr unsigned generate = workspaceMask(Workspace::GENERATE);
    constexpr unsigned animate = workspaceMask(Workspace::ANIMATE);
    if (inside(kPalettePanelPos, kPalettePanelSize))
        return sculpt | generate;
    if (inside(ivec2(4, 558), ivec2(120, 96)) || inside(kPartSizePanelPos, kPartSizePanelSize))
        return sculpt;
    if (inside(kPartsPanelPos, kPartsPanelSize))
        return sculpt | assemble | generate;
    if (inside(kHierarchyPanelPos, kHierarchyPanelSize) || inside(kLodPanelPos, kLodPanelSize) ||
        inside(kArrayPanelPos, kArrayPanelSize) ||
        inside(kComponentsPanelPos, kComponentsPanelSize))
        return assemble;
    if (inside(kBakePanelPos, kBakePanelSize))
        return generate;
    if (inside(kAnimPanelPos, kAnimPanelSize) || inside(kBonePanelPos, kBonePanelSize) ||
        inside(kSkeletonPanelPos, kSkeletonPanelSize))
        return animate;
    if (inside(kRecipesPanelPos, kRecipesPanelSize))
        return generate;
    for (const auto &panel : editor.dockedModulePanels_) {
        if (inside(panel.pos_, kModulePanelSize))
            return generate;
    }
    return 0;
}

void appendEditorFocusBounds(IREntity::EntityId entity, std::vector<vec3> &points) {
    if (entity == IREntity::kNullEntity)
        return;
    const auto world = IREntity::getComponentOptional<C_WorldTransform>(entity);
    if (!world)
        return;
    const auto set = IREntity::getComponentOptional<C_VoxelSetNew>(entity);
    const auto shape = IREntity::getComponentOptional<C_ShapeDescriptor>(entity);
    if (!set && !shape)
        return;
    const float radius =
        shape ? IRMath::SDF::boundingRadius((*shape)->shapeType_, (*shape)->params_) : 0.0f;
    for (unsigned corner = 0; corner < 8; ++corner) {
        const vec3 side((corner & 1u) != 0u, (corner & 2u) != 0u, (corner & 4u) != 0u);
        if (set) {
            const vec3 local = side * vec3((*set)->size_) - vec3(0.5f);
            points.push_back(voxelSetLocalToWorld(**set, **world, local));
        } else {
            const vec3 local = (side * 2.0f - vec3(1.0f)) * radius;
            points.push_back(
                (*world)->translation_ +
                IRMath::rotateVectorByQuat((*world)->scale_ * local, (*world)->rotation_)
            );
        }
    }
}

std::vector<vec3> editorFocusPoints(const EditorState &editor) {
    std::vector<vec3> points;
    if (editor.motionPreview_.active()) {
        for (const auto &part : editor.entityScene_.parts())
            appendEditorFocusBounds(editor.motionPreview_.part(part.id_), points);
    } else if (editor.localEdit_.active())
        appendEditorFocusBounds(editor.localEdit_.proxy(), points);
    else if (const auto *part = editor.entityScene_.selectedPart(); editor.entitySceneMode_ && part)
        appendEditorFocusBounds(part->entity_, points);
    else if (editor.entitySceneMode_) {
        for (const auto &part : editor.entityScene_.parts())
            appendEditorFocusBounds(part.entity_, points);
    } else
        appendEditorFocusBounds(editor.editableVoxelSet_, points);
    return points;
}

vec3 editorPlaneCenter(const EditorState &editor) {
    if (!editor.motionPreview_.active()) {
        if (const auto plane = editorConstructionPlane(editor))
            return plane->center();
    }
    // A shape, detached part or staged preview has no editable grid. Orbit
    // about the base of the volume that Focus frames in that workspace.
    const auto points = editorFocusPoints(editor);
    if (!points.empty()) {
        vec3 low = points.front(), high = low;
        for (const auto point : points) {
            low = IRMath::min(low, point);
            high = IRMath::max(high, point);
        }
        return {(low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, high.z};
    }
    return editorStampPlane(editor).center();
}

void focusEditorWorkarea(EditorState &editor) {
    finishSculptStroke(editor);
    finishPartEdits();
    editor.documentStatus_ = focusEditorPoints(editorFocusPoints(editor))
                                 ? "FOCUSED IN THE CLEAR WORK AREA"
                                 : "FOCUS: SELECT CONTENT AND MAKE ROOM IN THE VIEWPORT";
}

void selectWorkspace(EditorState &editor, std::size_t i) {
    if (static_cast<Workspace>(i) != Workspace::SCULPT)
        closeLocalPartEdit(editor);
    finishSculptStroke(editor);
    finishPartEdits();
    editor.fillTool_.dragging_ = false;
    hideSculptGhost(editor);
    editor.shapesPanel_.setVisible(false);
    editor.workspace_ = static_cast<Workspace>(i);
    editor.loftTool_.active_ = false;
    if (editor.workspace_ != Workspace::ANIMATE && editor.workspace_ != Workspace::ALL) {
        editor.bonePaint_.active_ = false;
        editor.jointTool_.active_ = false;
        editor.anim_.playing_ = false;
    }
}

void updateWorkspaces(EditorState &editor) {
    if (editor.helpGuard_.blocked())
        return;
    if (authoringInteractionBlocked(editor))
        return;
    editor.docks_.restoreClipped();
    editor.shapesPanel_.setVisible(editor.shapesPanel_.visible());
    if (editor.localEditButton_ != IREntity::kNullEntity) {
        if (IRPrefab::Widget::wasClicked(editor.localEditButton_))
            IRCommand::invokeAction(kLocalEditAction.id_);
        const auto *part = editor.entityScene_.selectedPart();
        IRPrefab::Widget::setDisabled(
            editor.localEditButton_,
            !editor.localEdit_.active() && (!part || part->kind_ != EditorPartKind::VOXEL_SET)
        );
        IRPrefab::Widget::setButtonLabel(
            editor.localEditButton_,
            editor.localEdit_.active() ? "Done edit" : "Local edit"
        );
    }
    if (editor.documentStatusLabel_ != IREntity::kNullEntity) {
        IRPrefab::Widget::setLabelText(
            editor.documentStatusLabel_,
            clipToWidth(editor.documentStatus_, 450, widgetTextNow(IRRender::TextSize::SMALL))
        );
    }
    for (std::size_t i = 0; i < editor.workspaceButtons_.size(); ++i) {
        if (IRPrefab::Widget::wasClicked(editor.workspaceButtons_[i]))
            IRCommand::invokeAction(kWorkspaceActions[i].id_);
        const bool selected = static_cast<std::size_t>(editor.workspace_) == i;
        IRPrefab::Widget::setButtonLabel(
            editor.workspaceButtons_[i],
            selected ? std::string(kSelectedWorkspaceMark) + kWorkspaceLabels[i]
                     : kWorkspaceLabels[i]
        );
    }
    IREntity::forEachComponent<C_Widget>([&editor](IREntity::EntityId id, C_Widget &widget) {
        const auto &shapeWidgets = editor.shapesPanel_.widgets();
        if (std::find(shapeWidgets.begin(), shapeWidgets.end(), id) != shapeWidgets.end())
            return;
        const auto &previewWidgets = editor.motionPanel_.widgets();
        if (std::find(previewWidgets.begin(), previewWidgets.end(), id) != previewWidgets.end())
            return;
        const auto &lodWidgets = editor.lodPreviewPanel_.widgets();
        if (std::find(lodWidgets.begin(), lodWidgets.end(), id) != lodWidgets.end())
            return;
        const auto &documentWidgets = editor.documentPanel_.widgets();
        if (std::find(documentWidgets.begin(), documentWidgets.end(), id) != documentWidgets.end())
            return;
        auto found = editor.workspaceMembers_.find(id);
        if (found == editor.workspaceMembers_.end()) {
            const auto position = IREntity::getComponentOptional<C_GuiPosition>(id);
            if (!position)
                return;
            const unsigned mask =
                workspaceMembership(editor, editor.docks_.homePosition(id, (*position)->pos_));
            if (mask == 0)
                return;
            found = editor.workspaceMembers_.emplace(id, WorkspaceMember{mask}).first;
        }
        auto &member = found->second;
        bool allowed = editor.workspace_ == Workspace::ALL ||
                       (member.mask_ & workspaceMask(editor.workspace_)) != 0;
        if (editor.localEdit_.active()) {
            const auto position = IREntity::getComponentOptional<C_GuiPosition>(id);
            if (position) {
                const auto home = editor.docks_.homePosition(id, (*position)->pos_);
                if (home.x >= 4 && home.x < 124 && home.y >= 558 && home.y < 654)
                    allowed = false;
            }
        }
        if (!allowed) {
            editor.widgetHideReasons_.add(id, widget, HideReason::WORKSPACE);
        } else if (editor.widgetHideReasons_.contains(id, HideReason::WORKSPACE))
            editor.widgetHideReasons_.remove(id, HideReason::WORKSPACE);
    });
    if (editor.docks_.update(
            !editor.sculpt_.cameraInputBlocked_ && !authoringInteractionBlocked(editor)
        )) {
        finishSculptStroke(editor);
        editor.fillTool_.dragging_ = false;
        editor.shapePlacement_.cancel();
        hideSculptGhost(editor);
    }
    if (!editor.docks_.status().empty())
        editor.documentStatus_ = editor.docks_.status();
    if (editor.focusButton_ != IREntity::kNullEntity &&
        IRPrefab::Widget::wasClicked(editor.focusButton_))
        IRCommand::invokeAction(kFocusAction.id_);
    if (IRPrefab::Widget::wasClicked(editor.resetViewButton_))
        resetEditorView(editor);
    if (IRPrefab::Widget::wasClicked(editor.resetLayoutButton_))
        editor.docks_.reset();
    if (editor.initialFocusDelay_ > 0 && --editor.initialFocusDelay_ == 0) {
        if (editor.entitySceneMode_) {
            focusEditorWorkarea(editor);
        } else {
            const auto plane = editorStampPlane(editor);
            const vec3 first = plane.origin_ + vec3(-0.5f, -0.5f, plane.size_.z - 0.5f);
            const vec3 x(plane.size_.x, 0, 0), y(0, plane.size_.y, 0);
            focusEditorPoints(std::array{first, first + x, first + y, first + x + y});
        }
    }
}

} // namespace IRVoxelEditor
