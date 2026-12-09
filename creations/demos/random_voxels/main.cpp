// random_voxels — interactive voxel-recoloring demo.
//
// Builds an isometric field of voxel cubes and binds a family of one-shot
// recolor commands to keys. Each runs the same exclude-filtered query primitive —
// `IRSystem::executeQuery<C_VoxelSetNew, Exclude<C_Locked>>`, the run-now
// counterpart to a system tick — and rewrites every active voxel's color:
//   R  RANDOMIZE VOXELS  (the engine prefab Command<RANDOMIZE_VOXELS>)
//   H  CYCLE CHANNELS    (r,g,b) -> (g,b,r), a cheap hue-rotation-like shuffle
//   I  INVERT            255 - each channel
//   M  GRAYSCALE         Rec.601 luminance
// H / I / M are composed right here in the demo from the same public primitive,
// showing it as a reusable building block — no engine changes needed to add a
// new "visualize a mutation" command.
//
// Four corner pillars are tagged `C_Locked`, so every recolor skips them (the
// query's `Exclude<C_Locked>` filter) and they stay white while the field
// changes: a live, self-explaining demonstration of the exclude semantics.
//
// The help text in the top-left is the engine's registry-driven help overlay
// (`IRPrefab::HelpOverlay`), open from frame 0 in an interactive run and
// toggled with G. It lists every registered key binding with its description,
// so the scene is self-documenting with no bespoke HUD code. This is the
// growth seam: any new scene-mutation command registered in `initCommands()`
// automatically appears in that overlay — add a command, get a labelled,
// described hotkey for free.

#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_command.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>

// COMPONENTS
#include <irreden/common/components/component_local_transform.hpp>
#include <irreden/common/components/component_locked.hpp>
#include <irreden/voxel/components/component_voxel.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>
#include <irreden/render/components/component_canvas_ao_texture.hpp>
#include <irreden/render/components/component_canvas_light_volume.hpp>
#include <irreden/render/components/component_canvas_sun_shadow.hpp>
#include <irreden/render/components/component_triangle_canvas_textures.hpp>
#include <irreden/render/components/component_trixel_canvas_render_behavior.hpp>

// SYSTEMS
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/render/systems/system_lod_update.hpp>
#include <irreden/voxel/systems/system_rebuild_grid_voxels.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>
#include <irreden/input/systems/system_input_key_mouse.hpp>
#include <irreden/render/systems/system_voxel_to_trixel.hpp>
#include <irreden/render/systems/system_shapes_to_trixel.hpp>
#include <irreden/render/systems/system_build_light_occlusion_grid.hpp>
#include <irreden/render/systems/system_compute_voxel_ao.hpp>
#include <irreden/render/systems/system_bake_sun_shadow_map.hpp>
#include <irreden/render/systems/system_compute_sun_shadow.hpp>
#include <irreden/render/systems/system_compute_light_volume.hpp>
#include <irreden/render/systems/system_lighting_to_trixel.hpp>
#include <irreden/render/systems/system_text_to_trixel.hpp>
#include <irreden/render/systems/system_trixel_to_framebuffer.hpp>
#include <irreden/render/systems/system_framebuffer_to_screen.hpp>
#include <irreden/render/systems/system_gui_canvas_to_screen.hpp>
#include <irreden/render/systems/system_render_velocity_2d_iso.hpp>
#include <irreden/render/camera_controls.hpp>

// COMMANDS
#include <irreden/render/help_overlay.hpp>
#include <irreden/render/perf_hud.hpp>
#include <irreden/voxel/commands/command_randomize_voxels.hpp>

#include <list>

using namespace IRComponents;

namespace {

// Isometric field: a gridN x gridN carpet of small cubes, centered on origin.
constexpr int kGridN = 6;                      // cubes per side
constexpr IRMath::ivec3 kCubeDims{4, 4, 4};    // voxels per field cube
constexpr IRMath::ivec3 kPillarDims{4, 12, 4}; // taller corner landmark
constexpr float kSpacing = 6.0f;               // world-unit gap between cube centers

// Neutral color for the locked corner pillars — random recoloring never lands
// on flat white, so persistent white pillars read as intentionally fixed.
constexpr IRMath::Color kLockedColor{235, 238, 245, 255};

constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {2.0f, IRMath::vec2(0, 0), 0.0f, "zoom2_random_voxels"},
    {4.0f, IRMath::vec2(0, 0), 0.0f, "zoom4_random_voxels"},
};

int g_autoWarmupFrames = 0;

// Per-voxel color transforms for the demo-local recolor commands. Each is a
// pure function of the input color; alpha is preserved by registerVoxelRecolor,
// so these only need to move RGB.
using ColorFn = IRMath::Color (*)(IRMath::Color);

IRMath::Color cycleChannels(IRMath::Color c) {
    return IRMath::Color{c.green_, c.blue_, c.red_, c.alpha_};
}

IRMath::Color invertColor(IRMath::Color c) {
    return IRMath::Color{
        static_cast<uint8_t>(255 - c.red_),
        static_cast<uint8_t>(255 - c.green_),
        static_cast<uint8_t>(255 - c.blue_),
        c.alpha_
    };
}

IRMath::Color grayscaleColor(IRMath::Color c) {
    // Integer Rec.601 luminance: (77r + 150g + 29b) / 256 (weights sum to 256,
    // so a white voxel maps back to 255). Stays in integer math — no glm/std.
    const auto lum = static_cast<uint8_t>((77 * c.red_ + 150 * c.green_ + 29 * c.blue_) >> 8);
    return IRMath::Color{lum, lum, lum, c.alpha_};
}

// Bind a PRESSED key to a one-shot recolor over every active voxel, mirroring
// Command<RANDOMIZE_VOXELS>' contract (skip C_Locked sets, skip carved alpha-0
// voxels, preserve alpha) but parameterized by `transform`. `name` and
// `description` are what put the binding in the help overlay — the registry
// records only named PRESSED bindings.
void registerVoxelRecolor(
    int button, const char *name, const char *description, ColorFn transform
) {
    IRCommand::createCommand(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        button,
        [transform]() {
            IRSystem::executeQuery<C_VoxelSetNew, IRSystem::Exclude<C_Locked>>(
                [transform](C_VoxelSetNew &set) {
                    set.editVoxels([transform](int, C_Voxel &voxel, IRMath::vec3) {
                        if (voxel.color_.alpha_ == 0) {
                            return; // carved / inactive — keep the mask stable
                        }
                        const uint8_t alpha = voxel.color_.alpha_;
                        voxel.color_ = transform(voxel.color_);
                        voxel.color_.alpha_ = alpha; // preserve original alpha
                    });
                }
            );
        },
        IRInput::kModifierNone,
        IRInput::kModifierNone,
        name,
        description
    );
}

} // namespace

void initSystems();
void initCommands();
void attachMainCanvasLighting();
void initEntities();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: random_voxels");
    IREngine::init(argc, argv);
    g_autoWarmupFrames = IREngine::args().autoScreenshotWarmupFrames();

    initSystems();
    initCommands();
    initEntities();

    // Interactive runs open the help overlay from the first frame so the
    // hotkeys are discoverable; TOGGLE HELP (G) hides it. Scripted captures
    // keep it closed: the render-verify references gate the lit scene, not
    // overlay text.
    IRPrefab::HelpOverlay::setVisible(g_autoWarmupFrames == 0);

    IREngine::gameLoop();
    return 0;
}

// INPUT feeds key/mouse state; UPDATE keeps the voxel sets bound to the canvas
// pool (UPDATE_VOXEL_SET_CHILDREN sets each set's canvasEntity_ and uploads
// positions, which RANDOMIZE_VOXELS' `editVoxels` resync writes back into);
// RENDER is the full lighting stack over the canvas attachMainCanvasLighting
// equips, with TEXT_TO_TRIXEL inserted before the framebuffer composite so the
// overlay lands on screen.
void initSystems() {
    IRSystem::registerPipeline(
        IRTime::Events::INPUT,
        {IRSystem::createSystem<IRSystem::INPUT_KEY_MOUSE>()}
    );

    IRSystem::registerPipeline(
        IRTime::Events::UPDATE,
        {
            IRSystem::createSystem<IRSystem::LOD_UPDATE>(),
            IRSystem::createSystem<IRSystem::PROPAGATE_TRANSFORM>(),
            IRSystem::createSystem<IRSystem::UPDATE_VOXEL_SET_CHILDREN>(),
            IRSystem::createSystem<IRSystem::REBUILD_GRID_VOXELS>(),
            IRSystem::createSystem<IRSystem::REBUILD_GRID_VOXELS_IMPLICIT>(),
        }
    );

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.insert(
        renderPipeline.end(),
        {
            IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>(),
            IRSystem::createSystem<IRSystem::BUILD_LIGHT_OCCLUSION_GRID>(),
            IRSystem::createSystem<IRSystem::VOXEL_TO_TRIXEL_STAGE_1>(),
            IRSystem::createSystem<IRSystem::SHAPES_TO_TRIXEL>(),
            IRSystem::createSystem<IRSystem::COMPUTE_VOXEL_AO>(),
            IRSystem::createSystem<IRSystem::BAKE_SUN_SHADOW_MAP>(),
            IRSystem::createSystem<IRSystem::COMPUTE_SUN_SHADOW>(),
            IRSystem::createSystem<IRSystem::COMPUTE_LIGHT_VOLUME>(),
            IRSystem::createSystem<IRSystem::LIGHTING_TO_TRIXEL>(),
            // Overlay text -> gui canvas -> composite: TEXT_TO_TRIXEL clears
            // the gui canvas and owns the shared text resources HELP_OVERLAY
            // batches into, and both must precede TRIXEL_TO_FRAMEBUFFER for
            // the HUD to land on screen.
            IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>(),
            IRSystem::System<IRSystem::PERF_HUD>::create(),
            IRSystem::System<IRSystem::HELP_OVERLAY>::create(),
            IRSystem::createSystem<IRSystem::TRIXEL_TO_FRAMEBUFFER>(),
            IRSystem::createSystem<IRSystem::FRAMEBUFFER_TO_SCREEN>(),
            IRSystem::createSystem<IRSystem::GUI_CANVAS_TO_SCREEN>(),
        }
    );

    IRVideo::appendAutoScreenshotIfRequested(renderPipeline, g_autoWarmupFrames, kShots);

    IRSystem::registerPipeline(IRTime::Events::RENDER, renderPipeline);
}

// Scene-mutation commands come first so they head the top-left overlay; the
// standard camera keys (WASD / +- / ESC) fill out the rest. Register a new
// mutating command here and it auto-appears in the overlay with its hotkey —
// the intended growth seam for more "visualize a mutation" commands.
void initCommands() {
    // R: full random recolor — the engine prefab Command<RANDOMIZE_VOXELS>.
    IRCommand::createCommand<IRCommand::RANDOMIZE_VOXELS>(
        IRInput::KEY_MOUSE,
        IRInput::PRESSED,
        IRInput::kKeyButtonR
    );
    // H / I / M: more one-shot recolors, composed from the same exclude-filtered
    // query primitive but parameterized by a per-color transform.
    registerVoxelRecolor(
        IRInput::kKeyButtonH,
        "CYCLE CHANNELS",
        "ROTATE EACH VOXEL RGB TO GBR",
        cycleChannels
    );
    registerVoxelRecolor(IRInput::kKeyButtonI, "INVERT", "INVERT EVERY VOXEL COLOR", invertColor);
    registerVoxelRecolor(
        IRInput::kKeyButtonM,
        "GRAYSCALE",
        "DESATURATE BY REC.601 LUMINANCE",
        grayscaleColor
    );

    // G opens the F1-standard help overlay. Kept on G rather than F1
    // here because the overlay is this demo's whole HUD and G is what the
    // file-doc above advertises; registerToggleCommand takes the key.
    IRPrefab::HelpOverlay::registerToggleCommand(IRInput::kKeyButtonG);
    IRPrefab::PerfHud::registerToggleCommand();

    IRPrefab::Camera::registerStandardKeyboardCommands();
}

// The voxel-pool canvas prefab carries none of the lighting resources, so
// without these the lighting systems' archetype filter skips the main canvas
// and the scene renders flat. LIGHTING_TO_TRIXEL binds all three textures.
void attachMainCanvasLighting() {
    const IREntity::EntityId mainCanvas = IRRender::getActiveCanvasEntity();
    const IRMath::ivec2 canvasSize =
        IREntity::getComponent<C_TriangleCanvasTextures>(mainCanvas).size_;
    IREntity::setComponent(mainCanvas, C_CanvasAOTexture{canvasSize});
    IREntity::setComponent(mainCanvas, C_CanvasSunShadow{canvasSize});
    IREntity::setComponent(mainCanvas, C_CanvasLightVolume{});
    IREntity::setComponent(mainCanvas, C_TrixelCanvasRenderBehavior{});
}

// A gridN x gridN carpet of gradient-colored cubes. The four corners are taller
// pillars tagged C_Locked, so RANDOMIZE_VOXELS' `Exclude<C_Locked>` skips them
// and they stay white while the rest of the field reshuffles.
void initEntities() {
    attachMainCanvasLighting();

    const float half = (kGridN - 1) * 0.5f;
    // Two-axis gradient so the initial field reads as intentional and the
    // recolor is an obvious shuffle away from it.
    const auto channel = [](int v) { return static_cast<uint8_t>(40 + (200 * v) / (kGridN - 1)); };
    for (int i = 0; i < kGridN; ++i) {
        for (int j = 0; j < kGridN; ++j) {
            const IRMath::vec3 pos{(i - half) * kSpacing, 0.0f, (j - half) * kSpacing};

            const bool corner = (i == 0 || i == kGridN - 1) && (j == 0 || j == kGridN - 1);
            if (corner) {
                IREntity::createEntity(
                    C_LocalTransform{pos},
                    C_VoxelSetNew{kPillarDims, kLockedColor, true},
                    C_Locked{}
                );
                continue;
            }

            const IRMath::Color color{channel(i), channel(j), 170, 255};
            IREntity::createEntity(C_LocalTransform{pos}, C_VoxelSetNew{kCubeDims, color, true});
        }
    }
}
