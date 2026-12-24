"""Pin marked cardinal AO bindings and world-candidate lookup."""

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHADERS = ROOT / "engine/render/src/shaders"
SYSTEM = ROOT / "engine/prefabs/irreden/render/systems/system_compute_voxel_ao.hpp"
GRID_SYSTEM = ROOT / "engine/prefabs/irreden/render/systems/system_build_light_occlusion_grid.hpp"
PIPELINE = ROOT / "engine/prefabs/irreden/render/pipeline_suite_registry.hpp"
GENERATED_METAL = ROOT / "engine/render/src/shaders/generated_metal.json"
SHAPE_DEBUG = ROOT / "creations/demos/shape_debug/main.cpp"
VALIDATION_RENDER = ROOT / "docs/agents/VALIDATION-RENDER.md"


def assert_shader_contract(source):
    entity_declaration = "layout(rg32ui, binding = 5) readonly uniform uimage2D trixelEntityIds"
    grid_declaration = "layout(std430, binding = 28) readonly buffer LightOcclusionGrid"
    if entity_declaration not in source:
        raise AssertionError("AO entity-ID input is missing or has the wrong slot/access/format")
    if grid_declaration not in source:
        raise AssertionError("AO world-occupancy grid is missing or has the wrong buffer slot")
    if "isCardinalVoxelSurface(" not in source or "cardinalWorldVoxel" not in source:
        raise AssertionError("face-canonical cardinal AO is not provenance-gated")
    if "cardinalVoxelSurfaceCenter(" not in source:
        raise AssertionError("cardinal AO must recover the exact receiver surface")
    owner_cell = "candidateOrigin - float(candidateFaceId & 1) *"
    if source.count(owner_cell) != 2:
        raise AssertionError("contact candidate faces are not converted to owning voxel cells")
    if source.count("roundHalfUp(ownerCell)") != 2:
        raise AssertionError("grid coverage and occupancy reads must use the owning voxel cell")
    if source.count("crossAxisContactOcclusion(pos3D, faceId,") != 4:
        raise AssertionError("face-canonical AO must retain exactly four tangent candidates")
    if "if (cardinalWorldVoxel)" not in source:
        raise AssertionError("marked cardinal pixels do not broadcast the face result")
    if "contactGridCoversFace" not in source or "crossAxisContactOcclusionFromStore" not in source:
        raise AssertionError("out-of-window receivers must preserve the prior AO lookup")


def assert_system_contract(source):
    binding = "bindAsImage(5, TextureAccess::READ_ONLY, TextureFormat::RG32UI)"
    if source.count(binding) != 2:
        raise AssertionError("entity IDs must bind for main AO and restore after per-axis AO")
    main = source.find(binding)
    per_axis = source.find("dispatchPerAxisAO(*perAxisCanvases_")
    restore = source.rfind(binding)
    if not (main < per_axis < restore):
        raise AssertionError("slot 5 restore must follow the per-axis dispatches")
    if "worldOccupancyBuf_->bindBase(" not in source:
        raise AssertionError("AO must rebind world occupancy after geometry borrows slot 28")


def assert_grid_system_contract(source):
    if "Exclude<C_CanvasCamera, C_DetachedCanvas>" not in source:
        raise AssertionError("world occupancy must exclude every private canvas pool")


class VoxelAOFaceCanonicalContractTest(unittest.TestCase):
    def test_glsl_and_metal_share_face_canonical_contract(self):
        source = (SHADERS / "c_compute_voxel_ao_body.glsl").read_text()
        assert_shader_contract(source)
        mutant = source.replace(
            "candidateOrigin - float(candidateFaceId & 1)",
            "candidateOrigin - float(receiverFaceId & 1)",
        )
        with self.assertRaises(AssertionError):
            assert_shader_contract(mutant)
        self.assertIn('"name": "c_compute_voxel_ao"', GENERATED_METAL.read_text())

    def test_entity_id_image_is_bound_and_restored(self):
        source = SYSTEM.read_text()
        assert_system_contract(source)
        restore = source.rfind("bindAsImage(5")
        mutant = source[:restore] + source[restore:].replace(
            "bindAsImage(5, TextureAccess::READ_ONLY, TextureFormat::RG32UI)",
            "bindAsImage(5, TextureAccess::READ_ONLY, TextureFormat::RG16UI)", 1)
        with self.assertRaises(AssertionError):
            assert_system_contract(mutant)

    def test_grid_is_live_without_local_lights_and_ordered_before_ao(self):
        grid = GRID_SYSTEM.read_text()
        assert_grid_system_contract(grid)
        self.assertIn("if (IRRender::getAOEnabled())", grid)
        self.assertIn("includeOcclusionWindow(", grid)
        self.assertIn(
            "{IRSystem::BUILD_LIGHT_OCCLUSION_GRID, IRSystem::COMPUTE_VOXEL_AO}",
            PIPELINE.read_text(),
        )
        mutant = grid.replace(
            "Exclude<C_CanvasCamera, C_DetachedCanvas>",
            "Exclude<C_CanvasCamera>",
            1,
        )
        with self.assertRaises(AssertionError):
            assert_grid_system_contract(mutant)

    def test_contact_probe_has_an_isolated_cube_mask(self):
        source = SHAPE_DEBUG.read_text()
        self.assertIn("Color{80, 120, 220, 255}", source)
        self.assertIn('"aoContactDetached"', source)
        self.assertIn("detached.visible_ = false", source)
        self.assertIn("position.x < 0.0f && position.y < 0.0f", source)
        self.assertIn("position.x > 0.0f && position.y > 0.0f", source)
        for shot in ("ao_contact_yaw90", "ao_contact_yaw180", "ao_contact_yaw270"):
            self.assertIn(shot, source)

        validation = VALIDATION_RENDER.read_text()
        self.assertIn("| yaw | 0 | 15 | 30 | 45 | 60 | 75 | 90 | 180 | 270 |", validation)
        self.assertIn(
            "| minimum red occluded pixels | 3500 | 3500 | 3000 | 2200 | "
            "2300 | 1700 | 1600 | 3000 | 1600 |",
            validation,
        )
        self.assertIn("--dominant b --max-occluded-frac 0", validation)


if __name__ == "__main__":
    unittest.main()
