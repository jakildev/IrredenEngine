"""Pin marked cardinal AO bindings and world-candidate lookup in both backends."""

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHADERS = ROOT / "engine/render/src/shaders"
SYSTEM = ROOT / "engine/prefabs/irreden/render/systems/system_compute_voxel_ao.hpp"


def assert_shader_contract(source, metal):
    entity_declaration = (
        "texture2d<uint, access::read> trixelEntityIds [[texture(5)]]"
        if metal else
        "layout(rg32ui, binding = 5) readonly uniform uimage2D trixelEntityIds"
    )
    grid_declaration = (
        "device const LightOcclusionData *occlusion [[buffer(28)]]"
        if metal else
        "layout(std430, binding = 28) readonly buffer LightOcclusionGrid"
    )
    if entity_declaration not in source:
        raise AssertionError("AO entity-ID input is missing or has the wrong slot/access/format")
    if grid_declaration not in source:
        raise AssertionError("AO world-occupancy grid is missing or has the wrong buffer slot")
    if "isCardinalVoxelSurface(" not in source or "cardinalWorldVoxel" not in source:
        raise AssertionError("face-canonical cardinal AO is not provenance-gated")
    if "roundHalfUp(candidateOrigin)" not in source:
        raise AssertionError("contact candidates are not keyed by canonical world origin")
    if metal:
        if "const int3 tangents[4] = {t1, -t1, t2, -t2};" not in source or \
                "for (int contact = 0; contact < 4; ++contact)" not in source:
            raise AssertionError("face-canonical AO must retain exactly four tangent candidates")
    elif source.count("crossAxisContactOcclusion(pos3D, faceId,") != 4:
        raise AssertionError("face-canonical AO must retain exactly four tangent candidates")
    if "if (cardinalWorldVoxel)" not in source:
        raise AssertionError("marked cardinal pixels do not broadcast the face result")


def assert_system_contract(source):
    binding = "bindAsImage(5, TextureAccess::READ_ONLY, TextureFormat::RG32UI)"
    if source.count(binding) != 2:
        raise AssertionError("entity IDs must bind for main AO and restore after per-axis AO")
    main = source.find(binding)
    per_axis = source.find("dispatchPerAxisAO(*perAxisCanvases_")
    restore = source.rfind(binding)
    if not (main < per_axis < restore):
        raise AssertionError("slot 5 restore must follow the per-axis dispatches")


class VoxelAOFaceCanonicalContractTest(unittest.TestCase):
    def test_glsl_and_metal_share_face_canonical_contract(self):
        for suffix, folder in (("glsl", ""), ("metal", "metal/")):
            source = (SHADERS / folder / f"c_compute_voxel_ao_body.{suffix}").read_text()
            with self.subTest(backend=suffix):
                assert_shader_contract(source, suffix == "metal")
            mutant = source.replace("roundHalfUp(candidateOrigin)", "roundHalfUp(pos3D)", 1)
            with self.subTest(backend=suffix, mutation="receiver-keyed-candidate"):
                with self.assertRaises(AssertionError):
                    assert_shader_contract(mutant, suffix == "metal")

    def test_entity_id_image_is_bound_and_restored(self):
        source = SYSTEM.read_text()
        assert_system_contract(source)
        restore = source.rfind("bindAsImage(5")
        mutant = source[:restore] + source[restore:].replace(
            "bindAsImage(5, TextureAccess::READ_ONLY, TextureFormat::RG32UI)",
            "bindAsImage(5, TextureAccess::READ_ONLY, TextureFormat::RG16UI)", 1)
        with self.assertRaises(AssertionError):
            assert_system_contract(mutant)


if __name__ == "__main__":
    unittest.main()
