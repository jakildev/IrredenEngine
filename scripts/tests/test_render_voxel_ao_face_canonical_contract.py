"""Pin voxel contact AO bindings and receiver eligibility across render routes."""

import unittest
from pathlib import Path

from shader_contract_helpers import compact, extract_block, replace_once

ROOT = Path(__file__).resolve().parents[2]
SHADERS = ROOT / "engine/render/src/shaders"
SYSTEM = ROOT / "engine/prefabs/irreden/render/systems/system_compute_voxel_ao.hpp"
GRID_SYSTEM = ROOT / "engine/prefabs/irreden/render/systems/system_build_light_occlusion_grid.hpp"
LIGHTING_SYSTEM = ROOT / "engine/prefabs/irreden/render/systems/system_lighting_to_trixel.hpp"
PIPELINE = ROOT / "engine/prefabs/irreden/render/pipeline_suite_registry.hpp"
GENERATED_METAL = ROOT / "engine/render/src/shaders/generated_metal.json"
SHAPE_DEBUG = ROOT / "creations/demos/shape_debug/scenes/default_scene.cpp"
SHAPE_DEBUG_CAPTURE = ROOT / "creations/demos/shape_debug/shape_debug_capture.cpp"
VALIDATION_RENDER = ROOT / "docs/agents/VALIDATION-RENDER.md"


def assert_shader_contract(source):
    entity_declaration = "layout(rg32ui, binding = 5) readonly uniform uimage2D trixelEntityIds"
    grid_declaration = "layout(std430, binding = 28) readonly buffer LightOcclusionGrid"
    if entity_declaration not in source:
        raise AssertionError("AO entity-ID input is missing or has the wrong slot/access/format")
    if grid_declaration not in source:
        raise AssertionError("AO world-occupancy grid is missing or has the wrong buffer slot")
    if ("isCardinalVoxelFaceCanonicalSurface(" not in source or
            "cardinalFaceCanonicalVoxel" not in source):
        raise AssertionError("face-canonical cardinal AO is not provenance-gated")
    if "cardinalVoxelSurfaceCenter(" not in source:
        raise AssertionError("cardinal AO must recover the exact receiver surface")
    if source.count("roundHalfUp(voxelContactOwnerCell(") != 1:
        raise AssertionError("contact candidate faces are not converted to owning voxel cells")
    if source.count("= contactOwnerCell(") != 1 or source.count(
            "voxelContactGridBit(\n        contactOwnerCell(") != 1:
        raise AssertionError("grid coverage and occupancy reads must use the owning voxel cell")
    if source.count("crossAxisContact(contactPos3D, faceId,") != 4:
        raise AssertionError("face-canonical AO must retain exactly four tangent candidates")
    if "if (cardinalFaceCanonicalVoxel)" not in source:
        raise AssertionError("marked cardinal pixels do not broadcast the face result")
    if ("perAxisContact = perAxis && !decodeCutFace(receiverId)"
            not in compact(source)
            or "(perAxisContact || cardinalFaceCanonicalVoxel) &&" not in source
            or "else if (perAxisContact)" not in source):
        raise AssertionError("cut faces must skip both grid and fallback contacts")
    if "contactGridCoversFace" not in source or "crossAxisContactOcclusionFromStore" not in source:
        raise AssertionError("out-of-window receivers must preserve the prior AO lookup")


def assert_contact_kind(source):
    main = compact(extract_block(source, "void main()"))
    loop = compact(extract_block(source, "for (int dir = 0; dir < 4; ++dir)"))
    if ("receiverId = imageLoad(trixelEntityIds, pixel).xy;" not in main or
            "receiverVoxel = decodeEntityIdCardinalVoxel(receiverId);" not in main):
        raise AssertionError("contact kind must include fractional and cut voxels")
    if ("if (facing <= 0.0) continue; if (!perAxis) { if ("
            "decodeEntityIdCardinalVoxel(imageLoad(trixelEntityIds, samplePixel).xy) "
            "!= receiverVoxel) { continue; }" not in loop):
        raise AssertionError("single-canvas AO must reject mixed contacts after facing")
    if ("dot(beyondPos3D - pos3D, worldOutward) > kAOStaircaseStepHeight && "
            "decodeEntityIdCardinalVoxel(imageLoad(trixelEntityIds, beyondPixel).xy) "
            "== receiverVoxel) { continue; }" not in loop):
        raise AssertionError("a staircase must return to the same surface kind")


def assert_overflow_contract(source):
    for token in (
        "roundHalfUp(voxelContactOwnerCell(",
        "voxelContactGridCovers(ownerCell,",
        "voxelContactGridBit(ownerCell,",
        "if (gridCovers) return gridContacts;",
        "cellWord = overflowScratch[entryBase + 0u]",
        "aoEnabled != 0 && !overflowEntryIsCutFace(cellWord)",
        "voxelContactAO(contacts)",
        "packOverflowVoxelContacts(",
    ):
        if token not in source:
            raise AssertionError(f"overflow relight lost the store lane's contact rule: {token}")


def assert_system_contract(source):
    binding = "bindAsImage(5, TextureAccess::READ_ONLY, TextureFormat::RG32UI)"
    callback = compact(extract_block(source, "dispatchPerAxisCells("))
    axis_binding = f"tex.entityIds_.second->{binding}"
    if source.count(binding) != 3 or axis_binding not in callback.replace(" ->", "->"):
        raise AssertionError("per-axis AO must read the current axis's entity IDs")
    main = source.find("canvasTextures.getTextureEntityIds()")
    per_axis = source.find("dispatchPerAxisAO(*perAxisCanvases_")
    restore = source.find("mainTextures.getTextureEntityIds()")
    if not (0 <= main < source.find(binding) < per_axis < restore < source.rfind(binding)):
        raise AssertionError("slot 5 restore must follow the per-axis dispatches")
    if "worldOccupancyBuf_->bindBase(" not in source:
        raise AssertionError("AO must rebind world occupancy after geometry borrows slot 28")


def assert_grid_system_contract(source):
    if "Exclude<C_CanvasCamera, C_DetachedCanvas>" not in source:
        raise AssertionError("world occupancy must exclude every private canvas pool")


def assert_lattice_contract(common, stage2):
    for token in (
        "kEntityIdCardinalVoxelLatticeMaskInHighWord",
        "decodeEntityIdCardinalVoxelLattice",
        "isCardinalVoxelFaceCanonicalSurface",
        "encodeEntityIdCardinalVoxelLattice",
        "isIntegerLatticeVoxelPosition",
    ):
        if token not in common:
            raise AssertionError(f"missing lattice provenance contract: {token}")
    if "if (isIntegerLatticeVoxelPosition(voxelPosition.xyz))" not in stage2:
        raise AssertionError("fractional cardinal voxels must not receive lattice provenance")


class VoxelAOFaceCanonicalContractTest(unittest.TestCase):
    def test_single_canvas_contacts_and_stairs_match_receiver_kind(self):
        source = (SHADERS / "c_compute_voxel_ao_body.glsl").read_text()
        assert_contact_kind(source)
        for guard, replacement in (
            ("decodeEntityIdCardinalVoxel(receiverId)", "cardinalFaceCanonicalVoxel"),
            ("decodeEntityIdCardinalVoxel(imageLoad(trixelEntityIds, samplePixel).xy) "
             "!= receiverVoxel", "false"),
            ("decodeEntityIdCardinalVoxel(imageLoad(trixelEntityIds, beyondPixel).xy) "
             "== receiverVoxel", "true"),
            ("trixelEntityIds, beyondPixel", "trixelEntityIds, samplePixel"),
        ):
            with self.subTest(guard=guard), self.assertRaises(AssertionError):
                assert_contact_kind(replace_once(source, guard, replacement))

    def test_cut_faces_skip_grid_and_fallback_contacts(self):
        source = (SHADERS / "c_compute_voxel_ao_body.glsl").read_text()
        assert_shader_contract(source)
        for guard, replacement in (
            (" && !decodeCutFace(receiverId)", ""),
            ("perAxisContact ||", "perAxis ||"),
            ("else if (perAxisContact)", "else if (perAxis)"),
        ):
            with self.subTest(guard=guard), self.assertRaises(AssertionError):
                assert_shader_contract(replace_once(source, guard, replacement))

    def test_glsl_and_metal_share_face_canonical_contract(self):
        source = (SHADERS / "c_compute_voxel_ao_body.glsl").read_text()
        assert_shader_contract(source)
        mutant = source.replace(
            "roundHalfUp(voxelContactOwnerCell(",
            "roundHalfUp(perAxisContactCandidateOrigin(",
        )
        self.assertNotEqual(source, mutant)
        with self.assertRaises(AssertionError):
            assert_shader_contract(mutant)
        self.assertIn('"name": "c_compute_voxel_ao"', GENERATED_METAL.read_text())

    def test_overflow_relight_counts_the_same_grid_contacts(self):
        for name in ("c_light_overflow_faces.glsl", "metal/c_light_overflow_faces.metal"):
            source = (SHADERS / name).read_text()
            with self.subTest(shader=name):
                assert_overflow_contract(source)
                for token in (
                    "if (gridCovers) return gridContacts;",
                    "aoEnabled != 0",
                    " && !overflowEntryIsCutFace(cellWord)",
                ):
                    with self.assertRaises(AssertionError):
                        assert_overflow_contract(source.replace(token, ""))
        lighting = LIGHTING_SYSTEM.read_text()
        self.assertIn("occlusionGridBuf_->bindBase(", lighting)
        self.assertIn("kBufferIndex_OverflowOcclusionGrid", lighting)

    def test_entity_id_image_is_bound_and_restored(self):
        source = SYSTEM.read_text()
        assert_system_contract(source)
        with self.assertRaises(AssertionError):
            assert_system_contract(replace_once(
                source, "tex.entityIds_.second", "mainTextures.getTextureEntityIds()"
            ))
        restore = source.rfind("bindAsImage(5")
        mutant = source[:restore] + source[restore:].replace(
            "bindAsImage(5, TextureAccess::READ_ONLY, TextureFormat::RG32UI)",
            "bindAsImage(5, TextureAccess::READ_ONLY, TextureFormat::RG16UI)", 1)
        with self.assertRaises(AssertionError):
            assert_system_contract(mutant)

    def test_fractional_cardinal_voxels_keep_per_fragment_ao(self):
        common = (SHADERS / "ir_iso_common.glsl").read_text()
        stage2 = (SHADERS / "c_voxel_to_trixel_stage_2_body.glsl").read_text()
        assert_lattice_contract(common, stage2)
        mutant = stage2.replace(
            "if (isIntegerLatticeVoxelPosition(voxelPosition.xyz))",
            "if (true)",
            1,
        )
        with self.assertRaises(AssertionError):
            assert_lattice_contract(common, mutant)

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
        self.assertIn("C_LocalTransform{vec3(0.0f)}", source)
        self.assertIn("C_LocalTransform{vec3(12.49f, 0.49f, 0.49f)}", source)
        self.assertIn("detached.visible_ = false", source)
        self.assertIn("position.x < 0.0f && position.y < 0.0f", source)
        self.assertIn("position.x > 0.0f && position.y > 0.0f", source)
        capture = SHAPE_DEBUG_CAPTURE.read_text()
        for shot in ("ao_contact_yaw90", "ao_contact_yaw180", "ao_contact_yaw270"):
            self.assertIn(shot, capture)

        validation = VALIDATION_RENDER.read_text()
        self.assertIn("| yaw | 0 | 15 | 30 | 45 | 60 | 75 | 90 | 180 | 270 |", validation)
        self.assertIn(
            "| minimum red occluded pixels | 3500 | 3500 | 3000 | 2200 | "
            "2300 | 1700 | 1600 | 3000 | 1600 |",
            validation,
        )
        self.assertIn("--dominant b", validation)
        self.assertIn("--max-occluded-frac 0.2", validation)


if __name__ == "__main__":
    unittest.main()
