import subprocess
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
IR_FUNCTIONS = REPO_ROOT / "cmake" / "ir_functions.cmake"


class IrredenBundleAssetsTest(unittest.TestCase):
    def run_cmake(self, *args: str) -> None:
        subprocess.run(["cmake", *args], check=True, capture_output=True, text=True)

    def test_shader_staging_removes_source_absent_file(self) -> None:
        with tempfile.TemporaryDirectory() as temporary_directory:
            fixture = Path(temporary_directory)
            shaders = fixture / "engine" / "render" / "src" / "shaders" / "metal"
            shaders.mkdir(parents=True)
            (fixture / "engine" / "render" / "data").mkdir(parents=True)
            (fixture / "engine" / "data").mkdir(parents=True)
            (shaders / "live.metal").write_text("// retained source shader\n")
            (fixture / "probe.c").write_text("int main(void) { return 0; }\n")
            (fixture / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.20)\n"
                "project(irreden_bundle_assets_probe C)\n"
                "set(CMAKE_RUNTIME_OUTPUT_DIRECTORY \"${CMAKE_BINARY_DIR}/bin\")\n"
                f"include(\"{IR_FUNCTIONS.as_posix()}\")\n"
                "add_executable(asset_probe probe.c)\n"
                "irreden_bundle_assets(asset_probe)\n"
            )

            build = fixture / "build"
            self.run_cmake("-S", str(fixture), "-B", str(build))
            self.run_cmake("--build", str(build), "--target", "asset_probeAssets")

            staged_shaders = build / "bin" / "shaders" / "metal"
            stale_shader = staged_shaders / "stale.metal"
            stale_shader.write_text("// source-absent stale shader\n")

            self.run_cmake("--build", str(build), "--target", "asset_probeAssets")

            self.assertTrue((staged_shaders / "live.metal").is_file())
            self.assertFalse(stale_shader.exists())

    def test_creation_manifest_is_staged_beside_target(self) -> None:
        with tempfile.TemporaryDirectory() as temporary_directory:
            fixture = Path(temporary_directory)
            (fixture / "engine" / "render" / "src" / "shaders").mkdir(parents=True)
            (fixture / "engine" / "render" / "data").mkdir(parents=True)
            (fixture / "engine" / "data").mkdir(parents=True)
            (fixture / "probe.c").write_text("int main(void) { return 0; }\n")
            manifest = '{"version":1,"name":"Probe","targets":[]}\n'
            (fixture / "creation.json").write_text(manifest)
            (fixture / "CMakeLists.txt").write_text(
                "cmake_minimum_required(VERSION 3.20)\n"
                "project(irreden_bundle_assets_probe C)\n"
                "set(CMAKE_RUNTIME_OUTPUT_DIRECTORY \"${CMAKE_BINARY_DIR}/bin\")\n"
                f"include(\"{IR_FUNCTIONS.as_posix()}\")\n"
                "add_executable(asset_probe probe.c)\n"
                "irreden_bundle_assets(asset_probe)\n"
            )

            build = fixture / "build"
            self.run_cmake("-S", str(fixture), "-B", str(build))
            self.run_cmake("--build", str(build), "--target", "asset_probeAssets")

            self.assertEqual((build / "bin" / "creation.json").read_text(), manifest)


if __name__ == "__main__":
    unittest.main()
