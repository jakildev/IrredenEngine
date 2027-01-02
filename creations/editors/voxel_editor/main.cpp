#include "panels/panel_dependencies.hpp"
#include "construction/construction.hpp"
#include "construction/controller_systems.hpp"
#include "document/document.hpp"
#include "gesture_help.hpp"
#include "tools/tools.hpp"
#include "viewport.hpp"

#include <irreden/render/presentation.hpp>

namespace IRVoxelEditor {

using namespace IRComponents;
using namespace IRMath;

namespace {
EditorState g_editor;
constexpr IRPrefab::Presentation::Options kEditorPresentation{
    .escape_ = IRPrefab::Presentation::EscapeKey::UNBOUND,
    .widgets_ = IRPrefab::Presentation::WidgetOwner::CREATION
};
} // namespace

void finishPartEdits() {
    if (const auto *pending = g_editor.transformGesture_.pending()) {
        const auto after = snapshotPartTransform(g_editor.entityScene_, pending->partId_);
        if (auto edit = g_editor.transformGesture_.finish(after)) {
            const auto replay = [edit = *edit](bool redo) {
                applyPartTransform(
                    g_editor.entityScene_,
                    edit.partId_,
                    redo ? edit.after_ : edit.before_
                );
                refreshRecipeHandles(g_editor);
            };
            IRVoxelEditor::pushDocumentUndo(
                g_editor,
                {"TRANSFORM PART", [replay]() { replay(false); }, [replay]() { replay(true); }, {}}
            );
        }
    }
    if (const auto *pending = g_editor.lodGesture_.pending()) {
        const auto after = snapshotPartLodBand(g_editor.entityScene_, pending->partId_);
        if (auto edit = g_editor.lodGesture_.finish(after)) {
            const auto replay = [edit = *edit](bool redo) {
                applyPartLodBand(
                    g_editor.entityScene_,
                    edit.partId_,
                    redo ? edit.after_ : edit.before_
                );
                syncLodBandSliders(g_editor);
            };
            IRVoxelEditor::pushDocumentUndo(
                g_editor,
                {"PART LOD BAND", [replay]() { replay(false); }, [replay]() { replay(true); }, {}}
            );
        }
    }
}

bool cancelPartEdits() {
    bool cancelled = false;
    if (const auto *pending = g_editor.transformGesture_.pending()) {
        applyPartTransform(g_editor.entityScene_, pending->partId_, pending->before_);
        g_editor.transformGesture_.cancel();
        auto *drag = IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(
            g_editor.gizmoDragSystem_
        );
        drag->dragHandle_ = IREntity::kNullEntity;
        refreshRecipeHandles(g_editor);
        cancelled = true;
    }
    if (const auto *pending = g_editor.lodGesture_.pending()) {
        applyPartLodBand(g_editor.entityScene_, pending->partId_, pending->before_);
        g_editor.lodGesture_.cancel();
        syncLodBandSliders(g_editor);
        cancelled = true;
    }
    g_editor.suppressPartGesture_ = g_editor.suppressPartGesture_ || cancelled;
    g_editor.arrayPreviewRefresh_ = g_editor.arrayPreviewRefresh_ || cancelled;
    return cancelled;
}

void updatePartTransformHistory() {
    const auto *drag = IRSystem::getSystemParams<IRSystem::System<IRSystem::GIZMO_DRAG>>(
        g_editor.gizmoDragSystem_
    );
    if (drag->dragHandle_ == IREntity::kNullEntity) {
        if (g_editor.transformGesture_.active())
            finishPartEdits();
        return;
    }
    g_editor.arrayPreviewRefresh_ = true;
    if (g_editor.transformGesture_.active())
        return;
    for (const EditorPart &part : g_editor.entityScene_.parts()) {
        if (part.entity_ != drag->dragAnchor_)
            continue;
        auto before = IREntity::getComponent<C_LocalTransform>(part.entity_);
        before.translation_ = drag->dragStartAnchorPos_;
        before.rotation_ = drag->dragStartAnchorRot_;
        g_editor.transformGesture_.begin(part.id_, before);
        break;
    }
}

} // namespace IRVoxelEditor

void initSystems(IRVoxelEditor::EditorState &editor);
void initCommands();

// Lua host for --module, in EVAL mode (hot reload matters here, per-tick cost
// does not). Must register before IREngine::init, which runs the callbacks; a
// registration after init never runs.
void registerLuaBindings() {
    IREngine::registerLuaBindings([](IRScript::LuaScript &script) {
        script.bindLuaDrivenEcs();
        script.registerTypeFromTraits<C_LocalTransform>();
        script.registerTypeFromTraits<C_AutoSpin>();
        // initSystems places this instance right after WIDGET_INPUT, where a
        // module's IRGui onClick handlers need it.
        IRVoxelEditor::g_editor.widgetLuaDispatchId_ =
            script.registerPrefabSystem<IRSystem::WIDGET_LUA_DISPATCH>();
        script.setEcsDefaultMode(IRScript::EcsMode::EVAL);
        IRVoxelEditor::g_editor.moduleHost_.bind(script);
    });
}

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: voxel_editor");
    registerLuaBindings();
    IR_LOG_INFO("  Left-drag: AABB box-fill between drag-start and drag-end");
    IR_LOG_INFO("  Shift + left-drag: line-fill along dominant axis");
    IR_LOG_INFO("  Ctrl + left-click: face-fill (flood-fill axis-plane of hit face)");
    IR_LOG_INFO("  Left-click (no drag): place single voxel adjacent to hit face");
    IR_LOG_INFO("  I + any place gesture: place on the FAR side of the hit face");
    IR_LOG_INFO("    (on a top face that is BELOW it — the only way to grow downward)");
    IR_LOG_INFO("  Right-drag / Alt+left-drag: rotate; I+left: place inward; ERASE or V: remove");
    IR_LOG_INFO("  V: toggle erase-fill mode (left-click place/box/line/face gestures erase)");
    IR_LOG_INFO("  Escape: cancel active drag without committing");
    IR_LOG_INFO("  Middle-drag: pan camera");
    IR_LOG_INFO("  Two-finger swipe: orbit yaw/pitch; pinch: zoom under pointer; Shift+swipe: pan");
    IR_LOG_INFO("  Q/E: snap-rotate 90 deg CCW/CW");
    IR_LOG_INFO("  Home: reset camera; Space+left: pan");
    if constexpr (IRPlatform::kIsMacOS)
        IR_LOG_INFO("  Mac: Fn+Left (Home) or Cmd+0 resets; Option+drag orbits at the pointer");
    IR_LOG_INFO("  Ctrl+Z: undo  Ctrl+Y / Ctrl+Shift+Z: redo");
    IR_LOG_INFO("  X/Y/Z: toggle X/Y/Z mirror symmetry");
    IR_LOG_INFO("  Left/Right arrow: previous/next frame");
    IR_LOG_INFO("  P: play/pause  Shift+A: add frame  Shift+D: duplicate  Backspace: delete frame");
    IR_LOG_INFO("  L: toggle loop mode (LOOP / PING-PONG)");
    IR_LOG_INFO("  F: toggle loft mode (paint XZ+YZ profiles)  Enter: stamp  C: clear masks");
    IR_LOG_INFO("  J: toggle joint authoring  B: add joint to chain  R: start new chain");
    IR_LOG_INFO("  N: toggle bone-paint mode (click swatch in BONE panel to pick bone)");
    IR_LOG_INFO("  Joint arrows place (re-binds at release); rings FK-pose (live deform)");
    IR_LOG_INFO("  T: set current pose as bind (joint mode)");
    IREngine::args().numbers(
        "--scene-size",
        "editable voxel grid dims: X Y Z (interactive default 32 32 16)",
        3
    );
    // Authoring sessions: replay a recipe of editor gestures
    // through the GUI-test harness instead of the standing shot table. Needs
    // --auto-screenshot as well (that is what wires the harness at all).
    IREngine::args().enumValue(
        "--gui-session",
        "replay an authoring session's scripted gestures",
        IRVoxelEditor::Session::names(),
        "none"
    );
    IREngine::args().string(
        "--module",
        "load a creation module: runs <dir>/init.lua in the editor's Lua VM",
        ""
    );
    IREngine::args()
        .string("--module-files", "bind IRFile in the module VM under an existing directory", "");
    IREngine::args().string("--module-arg", "pass one string to IREditor.moduleArg()", "");
    IREngine::args()
        .string("--module-session", "replay an authoring session registered by --module", "");
    IREngine::args().flag(
        IRPrefab::GuiAudit::kLayoutCheckFlag,
        IRPrefab::GuiAudit::kLayoutCheckFlagHelp
    );
    IREngine::args().flag(
        "--reference-scene",
        "open the seeded diagnostic scene instead of a blank sculpt"
    );
    IREngine::args()
        .integer("--profile-frames", "time a fixed voxel shadow scene for N frames and exit", 0)
        .number(
            "--home-zoom",
            "reset view zoom (0 keeps current zoom)",
            IRVoxelEditor::g_editor.homeZoom_
        )
        .number(
            "--scroll-zoom-rate",
            "zoom octaves per vertical scroll unit",
            IRVoxelEditor::g_editor.scrollZoomRate_
        )
        .number("--profile-yaw", "fixed shadow profile camera yaw in degrees", 30.0f)
        .number("--profile-zoom", "fixed shadow profile camera zoom", 4.0f)
        .flag("--no-stage-timing", "collect wall-frame timing without GPU stage timestamps");
    IREngine::args().flag("--legacy-view", "use the yaw-only camera for compatibility validation");
    IREngine::args().string("--scroll-input", "scroll device: auto, wheel, or trackpad", "auto");
    IREngine::init(argc, argv);
    IRVoxelEditor::g_editor.sculpt_.referenceScene_ = IREngine::args().getFlag("--reference-scene");
    IRVoxelEditor::g_editor.guiAssertLatch_.layoutCheck_ =
        IREngine::args().getFlag(IRPrefab::GuiAudit::kLayoutCheckFlag);
    const auto exitCleanly = [](int code) {
        IRWindow::closeWindow();
        IREngine::gameLoop();
        return code;
    };
    auto &navigation = IRVoxelEditor::g_editor;
    navigation.homeZoom_ = IREngine::args().getFloat("--home-zoom");
    navigation.scrollZoomRate_ = IREngine::args().getFloat("--scroll-zoom-rate");
    if (!IRMath::isFinite(navigation.homeZoom_) ||
        (navigation.homeZoom_ != 0 &&
         (navigation.homeZoom_ < IRConstants::kTrixelCanvasZoomMin.x ||
          navigation.homeZoom_ > IRConstants::kTrixelCanvasZoomMax.x)) ||
        !IRMath::isFinite(navigation.scrollZoomRate_) || navigation.scrollZoomRate_ <= 0) {
        IR_LOG_ERROR(
            "Home zoom must be 0 or within the camera zoom range; scroll rate must be finite and "
            "positive."
        );
        return exitCleanly(2);
    }
    if (IREngine::args().wasProvided("--profile-frames")) {
        auto &editor = IRVoxelEditor::g_editor;
        editor.profileFrames_ = IREngine::args().getInt("--profile-frames");
        editor.profileYawDegrees_ = IREngine::args().getFloat("--profile-yaw");
        editor.profileZoom_ = IREngine::args().getFloat("--profile-zoom");
        if (editor.profileFrames_ <= 0 || !IRMath::isFinite(editor.profileYawDegrees_) ||
            !IRMath::isFinite(editor.profileZoom_) || editor.profileZoom_ <= 0.0f) {
            IR_LOG_ERROR("Profile requires positive frames/zoom and finite yaw/zoom");
            return exitCleanly(2);
        }
        for (const char *flag :
             {"--auto-screenshot",
              "--auto-record",
              "--gui-session",
              "--module",
              "--module-session",
              "--reference-scene",
              "--scene-size"}) {
            if (IREngine::args().wasProvided(flag)) {
                IR_LOG_ERROR("--profile-frames cannot be combined with {}", flag);
                return exitCleanly(2);
            }
        }
        IREngine::enableFrameTiming(true);
        IRRender::gpuStageTiming().enabled_ = !IREngine::args().getFlag("--no-stage-timing");
    } else if (
        IREngine::args().wasProvided("--profile-yaw") ||
        IREngine::args().wasProvided("--profile-zoom") ||
        IREngine::args().wasProvided("--no-stage-timing")
    ) {
        IR_LOG_ERROR("Profile options require --profile-frames");
        return exitCleanly(2);
    }
    {
        const std::vector<float> &dims = IREngine::args().getFloats("--scene-size");
        if (dims.size() == 3 && dims[0] >= 1.0f && dims[1] >= 1.0f && dims[2] >= 1.0f) {
            IRVoxelEditor::g_editor.editableSceneSize_ = ivec3(
                static_cast<int>(dims[0]),
                static_cast<int>(dims[1]),
                static_cast<int>(dims[2])
            );
        } else if (
            IREngine::args().getEnum("--gui-session") == "none" &&
            IREngine::args().getString("--module-session").empty() &&
            !IRVoxelEditor::g_editor.sculpt_.referenceScene_ &&
            !IREngine::args().wasProvided("--profile-frames") &&
            IREngine::args().autoScreenshotWarmupFrames() == 0
        ) {
            IRVoxelEditor::g_editor.editableSceneSize_ = {32, 32, 16};
        }
        IRVoxelEditor::g_editor.editableSceneOrigin_ =
            IRVoxelEditor::deriveSceneOrigin(IRVoxelEditor::g_editor.editableSceneSize_);
        IR_LOG_INFO(
            "Editor scene size: {}x{}x{} (origin {},{},{})",
            IRVoxelEditor::g_editor.editableSceneSize_.x,
            IRVoxelEditor::g_editor.editableSceneSize_.y,
            IRVoxelEditor::g_editor.editableSceneSize_.z,
            IRVoxelEditor::g_editor.editableSceneOrigin_.x,
            IRVoxelEditor::g_editor.editableSceneOrigin_.y,
            IRVoxelEditor::g_editor.editableSceneOrigin_.z
        );
    }
    // A module loads before the session builds: module_loaded resolves its
    // expectations against what the module registered.
    const std::string moduleDir = IREngine::args().getString("--module");
    const std::string moduleFiles = IREngine::args().getString("--module-files");
    const std::string moduleArg = IREngine::args().getString("--module-arg");
    const std::string moduleSession = IREngine::args().getString("--module-session");
    const std::string guiSession = IREngine::args().getEnum("--gui-session");
    const bool moduleFilesProvided = IREngine::args().wasProvided("--module-files");
    const bool moduleArgProvided = IREngine::args().wasProvided("--module-arg");
    if (moduleFilesProvided && moduleDir.empty()) {
        IR_LOG_ERROR("--module-files requires --module <dir>");
        return exitCleanly(2);
    }
    if (moduleArgProvided && moduleDir.empty()) {
        IR_LOG_ERROR("--module-arg requires --module <dir>");
        return exitCleanly(2);
    }
    if (!moduleSession.empty() && moduleDir.empty()) {
        IR_LOG_ERROR("--module-session requires --module <dir>");
        return exitCleanly(2);
    }
    if (!moduleSession.empty() && guiSession != "none") {
        IR_LOG_ERROR("--module-session cannot be combined with --gui-session {}", guiSession);
        return exitCleanly(2);
    }
    if (moduleFilesProvided) {
        std::error_code error;
        if (!std::filesystem::is_directory(moduleFiles, error)) {
            IR_LOG_ERROR("--module-files directory not found: {}", moduleFiles);
            return exitCleanly(2);
        }
        IRVoxelEditor::g_editor.moduleHost_.script().bindLuaFiles(moduleFiles);
    }
    IRVoxelEditor::g_editor.moduleHost_.setModuleArg(moduleArg);
    if (!moduleDir.empty()) {
        std::string error;
        if (!IRVoxelEditor::g_editor.moduleHost_.load(moduleDir, error)) {
            IR_LOG_ERROR("Module load failed: {}", error);
            return exitCleanly(2);
        }
        IR_LOG_INFO(
            "module_loaded dir={} components={} recipes={} panels={} sessions={}",
            moduleDir,
            IRVoxelEditor::g_editor.moduleHost_.componentCount(),
            IRVoxelEditor::g_editor.moduleHost_.recipes().size(),
            IRVoxelEditor::g_editor.moduleHost_.panelNames().size(),
            IRVoxelEditor::g_editor.moduleHost_.sessionNames().size()
        );
    }
    if (!moduleSession.empty()) {
        const std::vector<std::string> &names = IRVoxelEditor::g_editor.moduleHost_.sessionNames();
        if (std::find(names.begin(), names.end(), moduleSession) == names.end()) {
            std::string available;
            for (const std::string &name : names)
                available += (available.empty() ? "" : ", ") + name;
            IR_LOG_ERROR(
                "Unknown --module-session '{}'; registered module sessions: {}",
                moduleSession,
                available.empty() ? "(none)" : available
            );
            return exitCleanly(2);
        }
    }
    // Build the session recipe before the systems are wired — initSystems hands
    // its shot table to the harness. A recipe that cannot aim one of its
    // gestures is a hard error rather than a partial replay: a session that
    // silently drops an op authors the wrong entity and saves it anyway.
    IRVoxelEditor::g_editor.sessionId_ = moduleSession.empty()
                                             ? IRVoxelEditor::Session::idFromName(guiSession)
                                             : IRVoxelEditor::Session::Id::MODULE;
    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
        !IRVoxelEditor::g_editor.sculpt_.referenceScene_ &&
        IREngine::args().autoScreenshotWarmupFrames() > 0)
        IRVoxelEditor::g_editor.sessionId_ = IRVoxelEditor::Session::Id::SCULPT_WORKFLOW;
    if (IRVoxelEditor::g_editor.sessionId_ != IRVoxelEditor::Session::Id::NONE) {
        const IRVoxelEditor::Session::ModuleSessionSpec moduleSpec =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODULE_LOADED
                ? IRVoxelEditor::resolveModuleSessionSpec(IRVoxelEditor::g_editor)
                : IRVoxelEditor::Session::ModuleSessionSpec{};
        const IRVoxelEditor::Session::ComponentAttachSpec componentSpec =
            IRVoxelEditor::Session::usesComponentSpec(IRVoxelEditor::g_editor.sessionId_)
                ? IRVoxelEditor::resolveComponentAttachSpec(
                      IRVoxelEditor::g_editor,
                      IRVoxelEditor::g_editor.sessionId_
                  )
                : IRVoxelEditor::Session::ComponentAttachSpec{};
        const IRVoxelEditor::Session::CompositeProofSpec proofSpec =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::COMPOSITE_PROOF
                ? IRVoxelEditor::resolveCompositeProofSpec(IRVoxelEditor::g_editor)
                : IRVoxelEditor::Session::CompositeProofSpec{};
        const std::optional<IRVoxelEditor::ModuleSessionView> moduleView =
            IRVoxelEditor::g_editor.moduleHost_.loaded()
                ? std::optional<IRVoxelEditor::ModuleSessionView>{IRVoxelEditor::g_editor
                                                                      .moduleHost_.sessionView()}
                : std::nullopt;
        IRVoxelEditor::g_editor.session_ =
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MODULE
                ? IRVoxelEditor::g_editor.moduleHost_.buildSession(
                      moduleSession,
                      IRVoxelEditor::g_editor.editableSceneSize_,
                      IRVoxelEditor::g_editor.editableSceneOrigin_
                  )
                : IRVoxelEditor::Session::build(
                      IRVoxelEditor::g_editor.sessionId_,
                      IRVoxelEditor::g_editor.editableSceneSize_,
                      IRVoxelEditor::g_editor.editableSceneOrigin_,
                      !IREngine::args().getFlag("--legacy-view"),
                      moduleSpec,
                      componentSpec,
                      proofSpec,
                      moduleView ? &*moduleView : nullptr
                  );
        if (!IRVoxelEditor::g_editor.session_.ok()) {
            for (const std::string &error : IRVoxelEditor::g_editor.session_.errors_)
                IR_LOG_ERROR("Session recipe error: {}", error);
            return exitCleanly(1);
        }
        // Resolve the shot table only now that the recipe sits in the storage
        // it keeps for the whole run — the shots point into its segments.
        IRVoxelEditor::Session::resolveShots(IRVoxelEditor::g_editor.session_);
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SCREEN_ALIGNMENT) {
            for (int shot = 0;
                 shot < static_cast<int>(IRVoxelEditor::g_editor.session_.shots_.size());
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ = IRMath::radians(
                    static_cast<float>(IRVoxelEditor::screenAlignmentCase(shot).yawDegrees_)
                );
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::VIEWPORT_SCROLL) {
            for (int shot = 0; shot < IRVoxelEditor::Session::kViewportScrollShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::viewportScrollYaw(shot);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::CLICK_ORBIT) {
            for (int shot = 0; shot < IRVoxelEditor::kClickOrbitShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRMath::radians(static_cast<float>(IRVoxelEditor::clickOrbitYaw(shot)));
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::ARRAY_WORKFLOW) {
            for (int shot = 0; shot < IRVoxelEditor::Session::kArrayWorkflowShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::arrayWorkflowYaw(shot);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MATERIAL_TOOLS) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRMath::radians(shot % 2 == 0 ? 30.0f : 67.0f);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_CONTROLS ||
            IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_RESTORE) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::workspaceControlsYaw(
                        IRVoxelEditor::g_editor.sessionId_ ==
                                IRVoxelEditor::Session::Id::WORKSPACE_RESTORE
                            ? 5
                            : static_cast<int>(shot)
                    );
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_WORKFLOW) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::shapeWorkflowYaw(static_cast<int>(shot));
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_ERASE) {
            for (std::size_t shot = 0; shot < IRVoxelEditor::g_editor.session_.shots_.size();
                 ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::shapeEraseWorkflowYaw(static_cast<int>(shot));
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::REGION_TOOLS) {
            for (int shot = 0; shot < IRVoxelEditor::Session::kRegionToolShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRVoxelEditor::Session::regionToolYaw(shot);
        }
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHADOW_ROTATION) {
            for (int shot = 0; shot < IRVoxelEditor::kShadowRotationShotCount; ++shot)
                IRVoxelEditor::g_editor.session_.shots_[shot].render_.yawRadians_ =
                    IRMath::radians(IRVoxelEditor::shadowRotationYawDegrees(shot));
        }
        IR_LOG_INFO(
            "Authoring session '{}': {} segments, {} checks",
            IRVoxelEditor::g_editor.session_.name_,
            IRVoxelEditor::g_editor.session_.segments_.size(),
            IRVoxelEditor::g_editor.session_.checkStorage_.size()
        );
        IRVoxelEditor::bindSessionChecks(IRVoxelEditor::g_editor);
    }
    IRVoxelEditor::g_editor.documentsEnabled_ =
        (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
         IRVoxelEditor::g_editor.profileFrames_ == 0) ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::DOCUMENT_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::SHAPES_WORKFLOW ||
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::MOTION_PREVIEW;
    initSystems(IRVoxelEditor::g_editor);
    const auto surfaceLighting = IRUtility::envValue("IR_PERAXIS_SURFACE_LIGHTING");
    IRPrefab::PerAxisSurfaceLighting::setEnabled(!surfaceLighting || *surfaceLighting != "0");
    initCommands();
    const bool layoutFixture =
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_CONTROLS;
    const bool layoutRestore =
        IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::WORKSPACE_RESTORE;
    const std::string overridePath = IRUtility::envString("IR_EDITOR_LAYOUT_PATH");
    if (layoutFixture || layoutRestore || !overridePath.empty() ||
        (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
         IRVoxelEditor::g_editor.profileFrames_ == 0)) {
        const std::filesystem::path path = (layoutFixture || layoutRestore)
                                               ? "save_files/gui_layout_workflow.cfg"
                                           : !overridePath.empty() ? overridePath
                                                                   : "save_files/editor_layout.cfg";
        if (layoutFixture) {
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
        }
        IRVoxelEditor::g_editor.docks_.configure(path);
    }
    {
        auto &editor = IRVoxelEditor::g_editor;
        auto &preferences = editor.navigation_;
        if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
            editor.profileFrames_ == 0 && IRPrefab::ActionsWindow::userPreferencesAllowed()) {
            const std::string overridePath = IRUtility::envString("IR_EDITOR_NAVIGATION_PATH");
            const std::filesystem::path path =
                !overridePath.empty() ? overridePath : "save_files/editor_navigation.cfg";
            if (std::filesystem::exists(path)) {
                if (!preferences.load(path))
                    IR_LOG_WARN("Invalid navigation preferences: {}", path.string());
            } else if (!preferences.save(path)) {
                IR_LOG_WARN("Could not save navigation defaults: {}", path.string());
            }
        }
        if (IREngine::args().wasProvided("--home-zoom"))
            preferences.homeZoom_ = editor.homeZoom_;
        if (IREngine::args().wasProvided("--scroll-zoom-rate"))
            preferences.wheelZoomRate_ = editor.scrollZoomRate_;
        if (IREngine::args().wasProvided("--scroll-input")) {
            const auto mode = IREngine::args().getString("--scroll-input");
            if (mode == "wheel")
                preferences.scrollMode_ = IRVoxelEditor::NavigationScrollMode::WHEEL;
            else if (mode == "trackpad")
                preferences.scrollMode_ = IRVoxelEditor::NavigationScrollMode::TRACKPAD;
            else if (mode == "auto")
                preferences.scrollMode_ = IRVoxelEditor::NavigationScrollMode::AUTO;
            else {
                IR_LOG_ERROR("--scroll-input must be auto, wheel, or trackpad");
                return exitCleanly(2);
            }
        }
        editor.homeZoom_ = preferences.homeZoom_;
        editor.scrollZoomRate_ = preferences.wheelZoomRate_;
    }
    IRVoxelEditor::initEntities(IRVoxelEditor::g_editor);
    IRPrefab::HelpOverlay::setMouseRows(
        IRVoxelEditor::editorGestureRows(
            IRRender::isSpatialViewEnabled(),
            IRVoxelEditor::g_editor.navigation_.scrollMode_,
            IRPlatform::kIsMacOS
        )
    );
    IRRender::setHoveredTrixelVisible(false);
    if (!IRVoxelEditor::initModuleUi(IRVoxelEditor::g_editor))
        return exitCleanly(2);
    IRVoxelEditor::initComponentsUi(IRVoxelEditor::g_editor);
    IRVoxelEditor::updateWorkspaces(IRVoxelEditor::g_editor);
    IRVoxelEditor::g_editor.docks_.load();
    // Let the transform pipeline complete once before framing world-space bounds.
    if (IRVoxelEditor::g_editor.sessionId_ == IRVoxelEditor::Session::Id::NONE &&
        !IRVoxelEditor::g_editor.sculpt_.referenceScene_ &&
        IRVoxelEditor::g_editor.profileFrames_ == 0)
        IRVoxelEditor::g_editor.initialFocusDelay_ = 2;
    if (IRVoxelEditor::g_editor.profileFrames_ > 0) {
        using namespace IRVoxelEditor;
        auto &set = IREntity::getComponent<C_VoxelSetNew>(g_editor.editableVoxelSet_);
        if (!seedShadowRotationScene(set))
            return exitCleanly(2);
        g_editor.shadowRotationFingerprint_ = authoredVoxelFingerprint(set);
        g_editor.sculpt_.showGrid_ = false;
        hideSculptGhost(g_editor);
        IRRender::setRotationPivotMode(IRRender::RotationPivotMode::ORIGIN);
        IRRender::setCameraPosition2DIso(vec2(0.0f));
        IRRender::setCameraZoom(g_editor.profileZoom_);
        IRPrefab::Camera::setYaw(IRMath::radians(g_editor.profileYawDegrees_));
        IRRender::setSunIntensity(1.0f);
        IRRender::setSunAmbient(0.2f);
        IRRender::setSunShadowsEnabled(true);
        IRRender::setAOEnabled(false);
        IR_LOG_INFO(
            "EDITOR-SHADOW-PROFILE frames={} yaw={} zoom={} active={} hash={} surface={}",
            g_editor.profileFrames_,
            g_editor.profileYawDegrees_,
            g_editor.profileZoom_,
            g_editor.shadowRotationFingerprint_.active_,
            g_editor.shadowRotationFingerprint_.hash_,
            IRPrefab::PerAxisSurfaceLighting::isEnabled() ? 1 : 0
        );
    }
    if (IRVoxelEditor::g_editor.documentsEnabled_) {
        IRWindow::setCloseGuard([]() {
            using namespace IRVoxelEditor;
            if (g_editor.documentCloseApproved_)
                return true;
            stopMotionPreview(g_editor);
            settleDocumentEdits(g_editor);
            if (!g_editor.document_.dirty())
                return true;
            requestDocumentAction(g_editor, DocumentAction::CLOSE);
            return false;
        });
    }
    IREngine::gameLoop();
    return IRVoxelEditor::g_editor.profileFailed_ ? 1 : 0;
}

void initSystems(IRVoxelEditor::EditorState &editor) {
    IRVoxelEditor::g_editor.authoringPrimitives_.create();
    IRVoxelEditor::g_editor.authoringLines_.reserve(256);
    IRVoxelEditor::g_editor.authoringTriangles_.reserve(18);
    using IRVoxelEditor::RotateParams;

    IRVoxelEditor::g_editor.rotationGroupScratch_.reserve(IRVoxelEditor::kArrayMaxCount);
    IRVoxelEditor::g_editor.rotationSetScratch_.reserve(IRVoxelEditor::kArrayMaxCount);

    auto loftRenderSystem = IRVoxelEditor::createLoftRenderSystem(IRVoxelEditor::g_editor);

    const auto renderControllers = IRVoxelEditor::createRenderControllerSystems(editor);

    auto loftInputSystem = IRVoxelEditor::createLoftInputSystem(IRVoxelEditor::g_editor);

    const auto inputControllers = IRVoxelEditor::createInputControllerSystems(editor);

    auto placeEraseSystem = IRVoxelEditor::createPlaceEraseSystem(IRVoxelEditor::g_editor);

    std::list<IRSystem::SystemId> updatePipeline = IRPrefab::Pipeline::voxelUpdate(
        {.with_ = {IRPrefab::Pipeline::stage<IRSystem::GATE_VOXEL_SETS_BY_LOD>()}}
    );
    IRSystem::insertBefore(
        updatePipeline,
        IRSystem::PROPAGATE_TRANSFORM,
        IRSystem::createSystem<IRSystem::GIZMO_SCREEN_SPACE_SIZE>()
    );
    updatePipeline.insert(
        updatePipeline.end(),
        {IRSystem::createSystem<IRSystem::PROPAGATE_CANVAS_ROTATION>(),
         IRSystem::createSystem<IRSystem::REBUILD_DETACHED_VOXELS>(),
         IRSystem::createSystem<IRSystem::LIFETIME>()}
    );
    IRSystem::registerPipeline(IRTime::Events::UPDATE, updatePipeline);

    // INPUT pipeline. WIDGET_INPUT writes per-widget hover/press/fire
    // state; the palette poller reads that state to set the active
    // swatch; the place/erase system reads `isHovered` to suppress
    // scene clicks under the palette. Gizmo input lands after the
    // widget chain so an over-gizmo click doesn't trip the scene-
    // edit path either.
    const auto viewportControllers = IRVoxelEditor::createViewportControllerSystems(editor);

    // Scrubber + FPS sync. Runs in INPUT, after WIDGET_APPLY_SLIDER
    // so the drag value is already committed to C_WidgetSlider::currentValue_.
    // When the slider is pressed (user dragging), drives switchToFrame.
    // When not pressed, mirrors g_editor.anim_.activeFrame_ back onto the slider so
    // keyboard nav and playback keep the thumb in sync. Also pulls the FPS
    // slider value into g_editor.anim_.fps_ each tick.
    auto scrubberSystem = IRVoxelEditor::createScrubberSystem(IRVoxelEditor::g_editor);

    // Frame-based animation playback runs before the voxel-to-trixel stages
    // read C_VoxelSetNew::voxels().
    // tickPlayback returns the next frame index via out-param without
    // touching g_editor.anim_.activeFrame_ — that lets switchToFrame snapshot
    // the old active frame's voxels before swapping in the new one.
    auto animPlaybackSystem = IRVoxelEditor::createAnimationPlaybackSystem(IRVoxelEditor::g_editor);

    // LOD panel sync. Runs in INPUT after WIDGET_APPLY_SLIDER and
    // WIDGET_APPLY_CHECKBOX so this frame's drag or click is committed. A slider
    // acts while pressed and on its release frame; the band sliders keep
    // fine <= coarse by moving the slider not being dragged. The tier pin is
    // staged and flushes at this system's group boundary, before the UPDATE
    // LOD gate reads it.
    auto lodPanelSyncSystem = IRVoxelEditor::createLodPanelSyncSystem(IRVoxelEditor::g_editor);

    auto partSizePanelSyncSystem =
        IRVoxelEditor::createPartSizePanelSyncSystem(IRVoxelEditor::g_editor);

    // Layer panel sync. Runs in INPUT after WIDGET_APPLY_LIST and
    // WIDGET_APPLY_CHECKBOX so click state is already committed. Syncs
    // g_editor.layerManager_ ↔ the LAYERS panel widgets in both directions:
    //   - list click → setActiveLayer; keyboard nav mirrors back to selection
    //   - checkbox click → toggleLayerVisibility + applyLayerVisibility
    //   - add/delete buttons → addLayer / deleteLayer with voxel migration
    //   - layer manager state always mirrored to list items and checkbox
    auto layerSyncSystem = IRVoxelEditor::createLayerSyncSystem(IRVoxelEditor::g_editor);

    // Shape bake system: runs in INPUT after WIDGET_APPLY_LIST so the
    // list selection is committed, and after WIDGET_APPLY_SLIDER so slider
    // values are committed. Reads the BAKE button and fires applyFillSDF.
    auto bakeSystem = IRVoxelEditor::createBakeSystem(IRVoxelEditor::g_editor);

    auto arraySystem = IRVoxelEditor::createArraySystem(IRVoxelEditor::g_editor);

    auto recipesSystem = IRVoxelEditor::createRecipesSystem(IRVoxelEditor::g_editor);

    // Joint-authoring bind-pose sync (placement-vs-posing split). A
    // TRANSLATE_ARROW drag on a rig joint is authoring: recapture
    // the bind pose once at gesture end so bindPose_ tracks the authored
    // rest. A ROTATE_RING drag is FK posing and must NOT recapture — the
    // pose deforms the skinned voxels away from the bind by design (T
    // captures explicitly). Release is edge-detected against GIZMO_DRAG's
    // own state (handle → kNullEntity) so a plain scene click — or a drag
    // of a non-rig showcase gizmo — never touches the rig.
    const IRSystem::SystemId gizmoDragId = IRSystem::createSystem<IRSystem::GIZMO_DRAG>();
    const IRSystem::SystemId gizmoHoverId = IRSystem::createSystem<IRSystem::GIZMO_HOVER>();
    IRVoxelEditor::g_editor.gizmoHoverSystem_ = gizmoHoverId;
    IRVoxelEditor::g_editor.gizmoDragSystem_ = gizmoDragId;
    IRVoxelEditor::setTransformMode(IRVoxelEditor::g_editor, false);
    auto recipeHandleSystem = IRVoxelEditor::createRecipeHandleSystem(IRVoxelEditor::g_editor);
    auto partTransformHistorySystem =
        IRVoxelEditor::createPartTransformHistorySystem(IRVoxelEditor::g_editor);
    auto jointBindSyncSystem =
        IRVoxelEditor::createJointBindSyncSystem(IRVoxelEditor::g_editor, gizmoDragId);

    // Skeleton tree panel sync. Runs after WIDGET_APPLY_LIST so
    // list.selectedIndex_ already reflects any click from this frame.
    // Rebuilds list items from C_Skeleton.joints_ (names from C_JointName or
    // "bone_N" default), mirrors activeJointIdx_ <-> list selection, handles
    // rename button (writes C_JointName), and reparent button (rewrites
    // CHILD_OF + updates parentIdx_ + refreshes bindPose_).
    auto jointTreeSyncSystem = IRVoxelEditor::createJointTreeSyncSystem(IRVoxelEditor::g_editor);

    const auto documentSystem = IRVoxelEditor::createDocumentSystem(IRVoxelEditor::g_editor);

    const auto motionPreviewSystem =
        IRVoxelEditor::createMotionPreviewSystem(IRVoxelEditor::g_editor);
    const auto helpControllers = IRVoxelEditor::createHelpControllerSystems(editor);

    std::list<IRSystem::SystemId> inputPipeline = {
        helpControllers.prepare_,
        IRSystem::createSystem<IRSystem::HITBOX_MOUSE_TEST_GUI>(),
    };
    auto widgetInputSystems = IRPrefab::Widget::inputSystems(
        {IRComponents::WidgetKind::SLIDER,
         IRComponents::WidgetKind::LIST,
         IRComponents::WidgetKind::DROPDOWN,
         IRComponents::WidgetKind::TEXT_INPUT,
         IRComponents::WidgetKind::NUMBER_FIELD,
         IRComponents::WidgetKind::CHECKBOX,
         IRComponents::WidgetKind::BUTTON,
         IRComponents::WidgetKind::COLOR_SWATCH}
    );
    widgetInputSystems.insert(
        std::next(widgetInputSystems.begin()),
        {IRVoxelEditor::g_editor.widgetLuaDispatchId_, helpControllers.capture_}
    );
    inputPipeline.splice(inputPipeline.end(), widgetInputSystems);
    inputPipeline.insert(
        inputPipeline.end(),
        {IRSystem::System<IRSystem::WIDGET_SYNC_ACTION_HINTS>::create(),
         IRSystem::System<IRSystem::ACTIONS_WINDOW>::create(),
         documentSystem,
         motionPreviewSystem,
         viewportControllers.scroll_,
         scrubberSystem,
         layerSyncSystem,
         lodPanelSyncSystem,
         partSizePanelSyncSystem,
         loftInputSystem,
         bakeSystem,
         arraySystem,
         recipesSystem,
         inputControllers.palette_,
         inputControllers.bonePaint_,
         placeEraseSystem,
         gizmoHoverId,
         gizmoDragId,
         partTransformHistorySystem,
         recipeHandleSystem,
         jointBindSyncSystem,
         jointTreeSyncSystem}
    );
    IRSystem::registerPipeline(IRTime::Events::INPUT, inputPipeline);

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    IRPrefab::Camera::setGestureStartPredicate([]() {
        return IRVoxelEditor::canStartEditorCameraGesture(IRVoxelEditor::g_editor);
    });
    IRPrefab::Camera::setCursorPivotByDefault(true);
    IRPrefab::Camera::setCursorPivotOptions(viewportControllers.state_->focusOptions_);
    const auto legacyRotateStart = []() {
        return !IRRender::isSpatialViewEnabled() &&
               IRVoxelEditor::canStartEditorCameraGesture(IRVoxelEditor::g_editor);
    };
    IRSystem::getSystemParams<IRSystem::System<IRSystem::CAMERA_MOUSE_ROTATE>>(
        IRSystem::findSystem(IRSystem::CAMERA_MOUSE_ROTATE)
    )
        ->canStartGesture_ = legacyRotateStart;
    IRSystem::getSystemParams<IRSystem::System<IRSystem::CAMERA_KEY_DRAG_ROTATE>>(
        IRSystem::findSystem(IRSystem::CAMERA_KEY_DRAG_ROTATE)
    )
        ->canStartGesture_ = legacyRotateStart;
    renderPipeline.push_front(animPlaybackSystem);
    renderPipeline.push_front(viewportControllers.rotate_);
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    std::list<IRSystem::SystemId> worldPipeline = IRPrefab::Pipeline::worldRender(
        {IRPrefab::Pipeline::stage<IRSystem::UPDATE_JOINT_MATRICES>(),
         IRPrefab::Pipeline::stage<IRSystem::UPDATE_VOXEL_POSITIONS_GPU>(),
         IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>()}
    );
    IRSystem::insertBefore(
        worldPipeline,
        IRSystem::BUILD_LIGHT_OCCLUSION_GRID,
        IRVoxelEditor::createLodStableViewSystem(IRVoxelEditor::g_editor)
    );
    renderPipeline.splice(renderPipeline.end(), worldPipeline);
    auto widgetRenderSystems = IRPrefab::Widget::renderSystems(
        {IRComponents::WidgetKind::PANEL,
         IRComponents::WidgetKind::IMAGE,
         IRComponents::WidgetKind::LABEL,
         IRComponents::WidgetKind::BUTTON,
         IRComponents::WidgetKind::SLIDER,
         IRComponents::WidgetKind::CHECKBOX,
         IRComponents::WidgetKind::LIST,
         IRComponents::WidgetKind::TEXT_INPUT,
         IRComponents::WidgetKind::NUMBER_FIELD,
         IRComponents::WidgetKind::COLOR_SWATCH,
         IRComponents::WidgetKind::DROPDOWN}
    );
    widgetRenderSystems.insert(
        std::next(widgetRenderSystems.begin()),
        {loftRenderSystem, renderControllers.dockRender_}
    );
    widgetRenderSystems.insert(std::prev(widgetRenderSystems.end()), renderControllers.helpRender_);
    renderPipeline.splice(renderPipeline.end(), widgetRenderSystems);
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Presentation::renderSystems(IRVoxelEditor::kEditorPresentation)
    );
    std::list<IRSystem::SystemId> presentPipeline = IRPrefab::Pipeline::present(
        {.with_ = {
             IRPrefab::Pipeline::stage<IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER>(),
             IRPrefab::Pipeline::stage<IRSystem::DEBUG_OVERLAY>(),
             IRPrefab::Pipeline::stage<IRSystem::SPRITE_TO_SCREEN>(),
             IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()
         }}
    );
    IRSystem::insertAfter(
        presentPipeline,
        IRSystem::ENTITY_CANVAS_TO_FRAMEBUFFER,
        IRSystem::createFrameSystem("EditorAuthoringPrimitives", []() {
            IRVoxelEditor::drawAuthoringPrimitives(IRVoxelEditor::g_editor);
        })
    );
    IRSystem::insertAfter(
        presentPipeline,
        IRSystem::FRAMEBUFFER_TO_SCREEN,
        IRVoxelEditor::createLodCaptureSystem(IRVoxelEditor::g_editor)
    );
    renderPipeline.splice(renderPipeline.end(), presentPipeline);

    if (IREngine::args().autoScreenshotWarmupFrames() > 0) {
        IRVideo::GuiTestConfig cfg{};
        cfg.warmupFrames_ = IREngine::args().autoScreenshotWarmupFrames();
        cfg.settleFrames_ = 3;
        // An authoring session replaces the standing table with
        // its own segments; the Recipe owns that storage for the whole run.
        if (IRVoxelEditor::g_editor.sessionId_ != IRVoxelEditor::Session::Id::NONE) {
            cfg.shots_ = IRVoxelEditor::g_editor.session_.shots_.data();
            cfg.numShots_ = static_cast<int>(IRVoxelEditor::g_editor.session_.shots_.size());
        } else {
            IRVoxelEditor::buildStandingShots(IRVoxelEditor::g_editor);
            cfg.shots_ = IRVoxelEditor::g_editor.standingShots_.data();
            cfg.numShots_ = static_cast<int>(IRVoxelEditor::g_editor.standingShots_.size());
        }
        // Evaluate GUI assertions at each shot's capture frame. The
        // assertion tables themselves are populated later in initEntities (once
        // the widget entities exist), before the game loop fires this callback.
        cfg.onAssertFrame_ = [](int shotIndex, bool isCaptureFrame) {
            IRVoxelEditor::onGuiAssertFrame(IRVoxelEditor::g_editor, shotIndex, isCaptureFrame);
        };
        renderPipeline.push_back(IRVideo::createGuiTestSystem(cfg));
    }

    IRPrefab::Presentation::appendProbeIfRequested(
        renderPipeline,
        IRVoxelEditor::kEditorPresentation
    );
    if (IRVoxelEditor::g_editor.profileFrames_ > 0)
        renderPipeline.push_back(IRVoxelEditor::createShadowProfileSystem(IRVoxelEditor::g_editor));
    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

void initCommands() {
    using namespace IRVoxelEditor;
    registerHistoryCommands(g_editor);
    IRPrefab::Presentation::registerCommands(kEditorPresentation);
    registerViewCommands(g_editor);
    registerSculptCommands(g_editor);
    registerFrameCommands(g_editor);
    registerModeCommands(g_editor);
    registerPartCommands(g_editor);
    registerDocumentCommands(g_editor);
    registerEditorActions(g_editor);
}
