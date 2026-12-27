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
// The help text in the top-left comes from the standard presentation suite.
// F1 and backtick toggle it, F3 toggles the performance HUD, and Escape opens
// settings. It lists every registered key binding with its description, so
// the scene is self-documenting with no bespoke HUD code. This is the
// growth seam: any new scene-mutation command registered in `initCommands()`
// automatically appears in that overlay — add a command, get a labelled,
// described hotkey for free.

#include <irreden/ir_engine.hpp>
#include <irreden/ir_system.hpp>
#include <irreden/ir_entity.hpp>
#include <irreden/ir_command.hpp>
#include <irreden/ir_input.hpp>
#include <irreden/ir_render.hpp>
#include <irreden/render/hover_help.hpp>
#include <irreden/render/pipeline_suite_present.hpp>
#include <irreden/render/pipeline_suite_voxel_update.hpp>
#include <irreden/render/pipeline_suite_world_render.hpp>
#include <irreden/render/presentation.hpp>
#include <irreden/ir_video.hpp>
#include <irreden/ir_math.hpp>
#include <irreden/ir_constants.hpp>

// COMPONENTS
#include <irreden/entity/components/component_local_transform.hpp>
#include <irreden/common/components/component_locked.hpp>
#include <irreden/render/components/component_voxel.hpp>
#include <irreden/voxel/components/component_voxel_set.hpp>

// SYSTEMS
#include <irreden/update/systems/system_propagate_transform.hpp>
#include <irreden/render/systems/system_lod_update.hpp>
#include <irreden/voxel/systems/system_rebuild_grid_voxels.hpp>
#include <irreden/voxel/systems/system_update_voxel_set_children.hpp>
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
#include <irreden/render/systems/system_screen_text.hpp>
#include <irreden/render/camera_controls.hpp>

// COMMANDS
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

constexpr IRVideo::AutoScreenshotShot kDefaultView{2.0f, IRMath::vec2(0, 0), 0.0f, "default_view"};
constexpr IRVideo::AutoScreenshotShot kShots[] = {
    {2.0f, IRMath::vec2(0, 0), 0.0f, "zoom2_random_voxels"},
    {4.0f, IRMath::vec2(0, 0), 0.0f, "zoom4_random_voxels"},
    kDefaultView,
};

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
void initEntities();

int main(int argc, char **argv) {
    IR_LOG_INFO("Starting creation: random_voxels");
    IREngine::init(argc, argv);

    initSystems();
    initCommands();
    initEntities();
    IRPrefab::Presentation::applyDefaultView(kDefaultView);

    IREngine::gameLoop();
    return 0;
}

// INPUT feeds key/mouse state; UPDATE keeps the voxel sets bound to the canvas
// pool (UPDATE_VOXEL_SET_CHILDREN sets each set's canvasEntity_ and uploads
// positions, which RANDOMIZE_VOXELS' `editVoxels` resync writes back into);
// RENDER is the full lighting stack, with TEXT_TO_TRIXEL inserted before the
// framebuffer composite so the overlay lands on screen.
void initSystems() {
    IRSystem::registerPipeline(IRTime::Events::INPUT, IRPrefab::Presentation::inputSystems());
    IRSystem::registerPipeline(IRTime::Events::UPDATE, IRPrefab::Pipeline::voxelUpdate());

    std::list<IRSystem::SystemId> renderPipeline = IRPrefab::Camera::standardControlSystems();
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::RENDERING_VELOCITY_2D_ISO>());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::worldRender({IRPrefab::Pipeline::stage<IRSystem::SHAPES_TO_TRIXEL>()})
    );
    // TEXT_TO_TRIXEL owns the shared text resources HELP_OVERLAY batches into.
    renderPipeline.push_back(IRSystem::createSystem<IRSystem::TEXT_TO_TRIXEL>());
    renderPipeline.splice(renderPipeline.end(), IRPrefab::Presentation::renderSystems());
    renderPipeline.splice(
        renderPipeline.end(),
        IRPrefab::Pipeline::present({
            .with_ = {IRPrefab::Pipeline::stage<IRSystem::SCREEN_TEXT>()},
        })
    );

    IREngine::appendCaptureSystems(renderPipeline, kShots);
    IRPrefab::Presentation::appendProbeIfRequested(renderPipeline);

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
        "Rotate each voxel's red, green, and blue channels.",
        cycleChannels
    );
    registerVoxelRecolor(
        IRInput::kKeyButtonI,
        "INVERT",
        "Replace each color channel with its complement.",
        invertColor
    );
    registerVoxelRecolor(
        IRInput::kKeyButtonM,
        "GRAYSCALE",
        "Convert each voxel color to gray based on its brightness.",
        grayscaleColor
    );

    IRPrefab::Camera::registerStandardKeyboardCommands({.omit_ = {IRCommand::CLOSE_WINDOW}});
    IRPrefab::Presentation::registerCommands();
}

// A gridN x gridN carpet of gradient-colored cubes. The four corners are taller
// pillars tagged C_Locked, so RANDOMIZE_VOXELS' `Exclude<C_Locked>` skips them
// and they stay white while the rest of the field reshuffles.
void initEntities() {
    const float half = (kGridN - 1) * 0.5f;
    // Two-axis gradient so the initial field reads as intentional and the
    // recolor is an obvious shuffle away from it.
    const auto channel = [](int v) { return static_cast<uint8_t>(40 + (200 * v) / (kGridN - 1)); };
    for (int i = 0; i < kGridN; ++i) {
        for (int j = 0; j < kGridN; ++j) {
            const IRMath::vec3 pos{(i - half) * kSpacing, 0.0f, (j - half) * kSpacing};

            const bool corner = (i == 0 || i == kGridN - 1) && (j == 0 || j == kGridN - 1);
            if (corner) {
                const IREntity::EntityId pillar = IREntity::createEntity(
                    C_LocalTransform{pos},
                    C_VoxelSetNew{kPillarDims, kLockedColor, true},
                    C_Locked{}
                );
                IRPrefab::HoverHelp::set(pillar, "Locked pillar. Recolor commands skip it.");
                continue;
            }

            const IRMath::Color color{channel(i), channel(j), 170, 255};
            const IREntity::EntityId cube = IREntity::createEntity(
                C_LocalTransform{pos},
                C_VoxelSetNew{kCubeDims, color, true}
            );
            IRPrefab::HoverHelp::set(cube, "Field cube. Every recolor command repaints it.");
            if (i == kGridN / 2 && j == kGridN / 2) {
                IRPrefab::HoverHelp::setProbeTarget(cube);
            }
        }
    }
}
