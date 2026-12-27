#include "panel_dependencies.hpp"
#include "../tools/tools.hpp"

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

// Hover help (#: editor F-series). The EditorHelpRender system draws the help
// text of whatever panel/control the cursor is over into the Quick help panel,
// sized to the longest help text. editor.helpEntries_ maps a widget to its
// one-line help and is populated in initEntities once the widgets exist; the
// smallest hovered hitbox wins so a control reads more specifically than the
// panel under it.
IRPrefab::Text::TextSpec helpTextSpec() {
    IRPrefab::Text::TextSpec spec;
    spec.font_ = IRPrefab::Widget::defaultTheme().font_;
    spec.sizePx_ = kHelpTextSizePx;
    spec.wrapWidth_ = kHelpPanelWidth - 2 * kHelpTextInsetX;
    return spec;
}

// Lines the longest help text wraps to under `text`.
int helpTextLines(const EditorState &editor, const IRPrefab::Text::TextSpec &text) {
    int lines = IRPrefab::Text::measure(kShortcutBadgeHelp, text).lineCount_;
    for (const char *guide : kWorkspaceGuides)
        lines = IRMath::max(lines, IRPrefab::Text::measure(guide, text).lineCount_);
    for (const auto &entry : editor.helpEntries_)
        lines = IRMath::max(lines, IRPrefab::Text::measure(entry.text_, text).lineCount_);
    return lines;
}

// The help panel holds its title bar over `lines` lines of `text`.
ivec2 helpPanelSize(int titleBar, int lines, const IRPrefab::Text::TextSpec &text) {
    return {
        kHelpPanelWidth,
        titleBar + IRPrefab::Text::blockHeight(lines, text) +
            2 * IRPrefab::Widget::defaultTheme().padding_
    };
}

// A toolbar button holding one line of `label` in `text`: the theme padding
// above and below it, twice that either side.
ivec2 toolbarButtonSize(std::string_view label, const IRPrefab::Text::TextSpec &text) {
    const int padding = IRPrefab::Widget::defaultTheme().padding_;
    return ivec2(IRPrefab::Text::measure(label, text).size_.x, IRPrefab::Text::lineHeight(text)) +
           ivec2(4 * padding, 2 * padding);
}

void setWidgetRect(IREntity::EntityId id, ivec2 pos, ivec2 size) {
    IREntity::getComponent<C_GuiPosition>(id).pos_ = pos;
    IREntity::getComponent<C_Widget>(id).size_ = size;
    if (auto hitbox = IREntity::getComponentOptional<C_HitBox2DGui>(id))
        (*hitbox)->size_ = size;
}

// Sizes the workspace tabs and the view/layout reset buttons to their labels in
// the toolbar face as `themeText`'s route draws it, flowing each row from its
// origin. A tab is sized for its selected form so selection never overflows it.
void fitToolbar(EditorState &editor, const IRPrefab::WidgetText::ThemeText &themeText) {
    const auto text = IRPrefab::Widget::detail::widgetTextSpec(
        themeText,
        IRRender::TextSize::SMALL,
        editor.toolbarFont_
    );
    const ivec2 cell(IRPrefab::Text::advance(text), IRPrefab::Text::lineHeight(text));
    if (cell == editor.toolbarCell_)
        return;
    editor.toolbarCell_ = cell;
    ivec2 pos = kWorkspaceTabsPos;
    for (std::size_t i = 0; i < editor.workspaceButtons_.size(); ++i) {
        const ivec2 size =
            toolbarButtonSize(std::string(kSelectedWorkspaceMark) + kWorkspaceLabels[i], text);
        setWidgetRect(editor.workspaceButtons_[i], pos, size);
        pos.x += size.x + kToolbarGap;
    }
    pos = kResetViewButtonPos;
    for (const auto &[button, label] :
         {std::pair{editor.resetViewButton_, kResetViewLabel},
          std::pair{editor.resetLayoutButton_, kResetLayoutLabel}}) {
        const ivec2 size = toolbarButtonSize(label, text);
        setWidgetRect(button, pos, size);
        pos.x += size.x + kToolbarGap;
    }
}

void logLayerState(const EditorState &editor) {
    for (const auto &r : editor.layerManager_.layers()) {
        IR_LOG_INFO(
            "  layer {} '{}' visible={} {}",
            r.id_,
            r.name_,
            r.visible_,
            r.id_ == editor.layerManager_.activeLayerId() ? "<active>" : ""
        );
    }
}

// Iterate the scene voxel set and activate or deactivate every voxel
// whose layer_id_ matches `layerId`. Called when a layer's visibility
// is toggled so the GPU sees the correct alpha immediately.
void applyLayerVisibility(const EditorState &editor, std::uint8_t layerId, bool visible) {
    if (editor.sceneVoxelSetEntity_ == IREntity::kNullEntity)
        return;
    auto &set = IREntity::getComponent<C_VoxelSetNew>(editor.sceneVoxelSetEntity_);
    set.editVoxels([&](int, C_Voxel &v, vec3) {
        if (v.layer_id_ != layerId)
            return;
        if (visible)
            v.activate();
        else
            v.deactivate();
    });
}

// Copy the editable target's live voxels into frames_[idx].voxels_.
// No-op when the editable target is not yet initialized (initCommands
// runs before initEntities, so command callbacks may fire before the
// editable set exists — guard rather than crash).
void snapshotLiveToFrame(EditorState &editor, int idx) {
    finishSculptStroke(editor);
    if (editor.entitySceneMode_ || editor.editableVoxelSet_ == IREntity::kNullEntity)
        return;
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    editor.anim_.frames_[idx].voxels_.assign(vs.voxels_.begin(), vs.voxels_.end());
}

// Copy frames_[idx].voxels_ into the editable target's live voxels.
// A size mismatch — fresh-blank frame inserted by addBlankFrame whose
// voxels_ has never been populated — fills the live voxels with
// transparent cells instead.
void loadFrameToLive(const EditorState &editor, int idx) {
    if (editor.entitySceneMode_ || editor.editableVoxelSet_ == IREntity::kNullEntity)
        return;
    auto &vs = IREntity::getComponent<C_VoxelSetNew>(editor.editableVoxelSet_);
    auto &nf = editor.anim_.frames_[idx];
    if (nf.voxels_.size() == vs.voxels_.size()) {
        std::copy(nf.voxels_.begin(), nf.voxels_.end(), vs.voxels_.begin());
    } else {
        C_Voxel blank{Color{0, 0, 0, 0}};
        std::fill(vs.voxels_.begin(), vs.voxels_.end(), blank);
    }
    // Both branches write the raw `voxels_` span, so the set's derived state has
    // to be rebuilt for the arriving frame — the same contract every edit path
    // here already honours through commitStroke and history replay
    // (engine/prefabs/irreden/voxel/CLAUDE.md).
    //
    // The load-bearing half is the pool's active mask. It mirrors
    // `color_.alpha_ != 0`, it is what `c_voxel_visibility_compact` reads
    // *instead of* alpha, and it lives in the pool rather than in the
    // voxel records — so copying records updates alpha and leaves the mask
    // describing the frame that just left. A step then renders a blend of the
    // two poses: cells the departing frame had inactive stay culled however live
    // the arriving frame says they are. Every alpha-reading check still passes,
    // which is why the bird session asserts the mask directly: a wingless
    // frame 1 passes every alpha check and fails only the mask check.
    vs.resyncAfterRawEdits();
}

void addAnimationFrame(EditorState &editor) {
    if (!canEditAnimationFrames(editor))
        return;
    markDocumentEdited(editor);
    snapshotLiveToFrame(editor, editor.anim_.activeFrame_);
    editor.anim_.addBlankFrame();
    auto &contexts = editor.frameUndoContexts_;
    contexts.insert(contexts.begin() + editor.anim_.activeFrame_, IRPrefab::Undo::createContext());
    IRPrefab::Undo::selectContext(contexts[editor.anim_.activeFrame_]);
    loadFrameToLive(editor, editor.anim_.activeFrame_);
    IR_LOG_INFO(
        "Added blank frame {} / {}",
        editor.anim_.activeFrame_ + 1,
        editor.anim_.frameCount()
    );
}

void duplicateAnimationFrame(EditorState &editor) {
    if (!canEditAnimationFrames(editor))
        return;
    markDocumentEdited(editor);
    snapshotLiveToFrame(editor, editor.anim_.activeFrame_);
    editor.anim_.duplicateCurrentFrame();
    auto &contexts = editor.frameUndoContexts_;
    contexts.insert(contexts.begin() + editor.anim_.activeFrame_, IRPrefab::Undo::createContext());
    IRPrefab::Undo::selectContext(contexts[editor.anim_.activeFrame_]);
    IR_LOG_INFO(
        "Duplicated frame {} / {}",
        editor.anim_.activeFrame_ + 1,
        editor.anim_.frameCount()
    );
}

// Snapshot the live voxels into the active frame, then load frame
// `frameIndex` into the live target. Out-of-range and same-frame are
// no-ops. Selects the frame's history context so undo reaches only into the
// active frame.
void switchToFrame(EditorState &editor, int frameIndex) {
    if (!canEditAnimationFrames(editor))
        return;
    if (frameIndex < 0 || frameIndex >= editor.anim_.frameCount())
        return;
    if (frameIndex == editor.anim_.activeFrame_)
        return;

    snapshotLiveToFrame(editor, editor.anim_.activeFrame_);
    editor.anim_.activeFrame_ = frameIndex;
    loadFrameToLive(editor, frameIndex);
    if (frameIndex < static_cast<int>(editor.frameUndoContexts_.size())) {
        IRPrefab::Undo::selectContext(editor.frameUndoContexts_[frameIndex]);
    }

    // Mirror the new frame index onto the scrubber widget (keyboard nav).
    if (editor.scrubberSlider_ != IREntity::kNullEntity) {
        IRPrefab::Widget::setSliderValue(editor.scrubberSlider_, static_cast<float>(frameIndex));
    }

    IR_LOG_INFO(
        "Frame: {} / {}  [{}  {:.0f} FPS]",
        editor.anim_.activeFrame_ + 1,
        editor.anim_.frameCount(),
        editor.anim_.playing_ ? "PLAYING" : "PAUSED",
        editor.anim_.fps_
    );
}

} // namespace IRVoxelEditor
