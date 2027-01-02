#ifndef EDITOR_SESSION_CHECKS_H
#define EDITOR_SESSION_CHECKS_H

#include "../editor_state.hpp"

#include <span>

namespace IRVoxelEditor {

// Wraps each predicate's context in a SessionCheckBinding the editor owns. Call
// once per table, after it is in the storage it keeps for the run.
void bindAssertions(EditorState &editor, std::span<IRPrefab::GuiTest::Assertion> assertions);
void bindSessionChecks(EditorState &editor);

// The standing shot table and its assertions, replayed when no session runs.
// The assertions name widget entities, so they are built after the widgets.
void buildStandingShots(EditorState &editor);
void buildStandingAssertions(EditorState &editor);

void onGuiAssertFrame(EditorState &editor, int shotIndex, bool isCaptureFrame);
void onSessionAssertFrame(EditorState &editor, int shotIndex, bool isCaptureFrame);

// Per-session scene setup, run from onSessionAssertFrame ahead of the events.
void prepareScreenAlignment(EditorState &editor, int shotIndex);
void prepareCameraGestures(EditorState &editor, int shotIndex);
void prepareClickOrbit(EditorState &editor, int shotIndex);
void prepareRegionTools(EditorState &editor, int shotIndex);
void prepareArrayWorkflow(EditorState &editor, int shotIndex);
void prepareLodWorkflowShot(EditorState &editor);
void prepareShadowRotation(EditorState &editor, int shotIndex);
void prepareShapesErase(EditorState &editor);
void prepareSpatialNavigation(EditorState &editor, int shot);
void prepareHelpText(EditorState &editor, int shotIndex);
IRMath::vec2 resolveWorkspaceAim(const EditorState &editor, IRMath::vec2 point);
IRMath::vec2 resolveHelpControlAim(IRMath::vec2 point);
IRMath::ivec3 screenAlignmentSourceCell(const EditorState &editor);

// What a module-backed session expects, read from its session_expect.lua
// before the recipe is built.
Session::ComponentAttachSpec resolveComponentAttachSpec(EditorState &editor, Session::Id id);
Session::ModuleSessionSpec resolveModuleSessionSpec(EditorState &editor);
Session::CompositeProofSpec resolveCompositeProofSpec(EditorState &editor);

} // namespace IRVoxelEditor

#endif // EDITOR_SESSION_CHECKS_H
