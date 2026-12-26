"""Hermetic tests for lint_pipeline_create_edges.py: fixture trees with a
registry and stage headers, plus one run over the repository itself.
"""
import importlib.util
import io
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

_SCRIPTS = Path(__file__).resolve().parent.parent
_spec = importlib.util.spec_from_file_location(
    "lint_pipeline_create_edges", _SCRIPTS / "lint_pipeline_create_edges.py"
)
lint = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(lint)

REGISTRY = """
namespace IRPrefab::Pipeline {
inline constexpr StageRow kWorldRender[] = {
    {IRSystem::PROVIDER, true},
    {IRSystem::OPTIONAL_STAGE, false},
    {IRSystem::CONSUMER, true},
};
inline constexpr CreateEdge kCreateEdges[] = {
    // FrameData.
    {IRSystem::PROVIDER, IRSystem::CONSUMER},
%s
};
}
"""

PROVIDER = """
template <> struct System<PROVIDER> {
    static SystemId create() {
        IRRender::createNamedResource<Buffer>("FrameData", 64);
        IRRender::createNamedResource<Buffer>(
            "PlantedBuffer", 16
        );
        return registerSystem<PROVIDER>("Provider");
    }
};
"""

OPTIONAL_STAGE = """
template <> struct System<OPTIONAL_STAGE> {
    static SystemId create(Params params = {}) {
        // getNamedResource<Buffer>("PlantedBuffer") in a comment is not a lookup.
        auto *maybe = IRRender::getNamedResourceOrNull<Buffer>("PlantedBuffer");
        auto *engine = IRRender::getNamedResource<VAO>("QuadVAO");
        IRRender::createNamedResource<Texture2D>("OptionalTexture");
        return registerSystem<OPTIONAL_STAGE>("Optional");
    }
};
"""

CONSUMER = """
template <> struct System<CONSUMER> {
    void lazy() { IRRender::getNamedResource<Buffer>("PlantedBuffer"); }
    static SystemId create() {
        auto *frame = IRRender::getNamedResource<Buffer>("FrameData");
%s
        return registerSystem<CONSUMER>("Consumer");
    }
};
"""


class FixtureTree:
    def __init__(self, root: Path, extra_edge: str = "", planted_lookup: str = "",
                 headers=("PROVIDER", "OPTIONAL_STAGE", "CONSUMER")):
        registry = root / lint.REGISTRY
        registry.parent.mkdir(parents=True)
        registry.write_text(REGISTRY % extra_edge)
        systems = root / "engine/prefabs/irreden/render/systems"
        systems.mkdir()
        sources = {
            "PROVIDER": PROVIDER,
            "OPTIONAL_STAGE": OPTIONAL_STAGE,
            "CONSUMER": CONSUMER % planted_lookup,
        }
        for name in headers:
            (systems / f"system_{name.lower()}.hpp").write_text(sources[name])


def run(root: Path) -> tuple[int, str, str]:
    out, err = io.StringIO(), io.StringIO()
    with redirect_stdout(out), redirect_stderr(err):
        code = lint.main(["--root", str(root)])
    return code, out.getvalue(), err.getvalue()


class LintTest(unittest.TestCase):
    def setUp(self):
        self._temporary = tempfile.TemporaryDirectory()
        self.root = Path(self._temporary.name)

    def tearDown(self):
        self._temporary.cleanup()

    def test_agreeing_fixture_passes(self):
        FixtureTree(self.root)
        code, out, _ = run(self.root)
        self.assertEqual(code, 0, out)
        self.assertIn("1 edges over 3 rows agree", out)

    def test_planted_lookup_the_table_lacks_fails_naming_it(self):
        FixtureTree(
            self.root,
            planted_lookup=(
                '        auto *planted = IRRender::getNamedResource<Texture2D>("OptionalTexture");'
            ),
        )
        code, out, _ = run(self.root)
        self.assertEqual(code, 1)
        self.assertIn(
            "CONSUMER's create() looks up OptionalTexture, which OPTIONAL_STAGE's create() "
            "makes; kCreateEdges has no {OPTIONAL_STAGE, CONSUMER} edge",
            out,
        )

    def test_planted_lookup_from_an_optional_row_fails(self):
        FixtureTree(self.root)
        header = self.root / "engine/prefabs/irreden/render/systems/system_optional_stage.hpp"
        header.write_text(header.read_text().replace(
            "getNamedResourceOrNull<Buffer>", "getNamedResource<Buffer>"
        ))
        code, out, _ = run(self.root)
        self.assertEqual(code, 1)
        self.assertIn("kCreateEdges has no {PROVIDER, OPTIONAL_STAGE} edge", out)
        self.assertIn("system_optional_stage.hpp", out)

    def test_table_edge_no_header_backs_fails(self):
        FixtureTree(self.root, extra_edge="    {IRSystem::OPTIONAL_STAGE, IRSystem::CONSUMER},")
        code, out, _ = run(self.root)
        self.assertEqual(code, 1)
        self.assertIn("kCreateEdges lists {OPTIONAL_STAGE, CONSUMER}", out)

    def test_row_without_a_header_is_a_structural_error(self):
        FixtureTree(self.root, headers=("PROVIDER", "CONSUMER"))
        code, _, err = run(self.root)
        self.assertEqual(code, 2)
        self.assertIn("OPTIONAL_STAGE", err)

    def test_missing_registry_is_a_structural_error(self):
        code, _, err = run(self.root)
        self.assertEqual(code, 2)
        self.assertIn("registry not found", err)


class RepositoryTreeTest(unittest.TestCase):
    """The lint reads the committed tree. Its findings are graded by the Header
    Checks workflow, not here."""

    def assert_reads_the_tree(self, root):
        # Raises when the registry, a table or a stage header is not found.
        lint.check(root)
        rows, table = lint.read_registry(root)
        self.assertGreater(len(table), 0)
        self.assertIn("LIGHTING_TO_TRIXEL", rows)

    def test_lint_reads_the_committed_tree(self):
        self.assert_reads_the_tree(lint.REPO)

    def test_an_empty_or_unreadable_tree_is_caught(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            with self.assertRaises(lint.LintError):
                self.assert_reads_the_tree(root)
            registry = root / lint.REGISTRY
            registry.parent.mkdir(parents=True)
            registry.write_text(
                "StageRow kWorldRender[] = {{IRSystem::LIGHTING_TO_TRIXEL, true}};\n"
                "CreateEdge kCreateEdges[] = {};\n"
            )
            with self.assertRaises(lint.LintError):
                self.assert_reads_the_tree(root)
            (registry.parent / "stage.hpp").write_text(
                "struct System<LIGHTING_TO_TRIXEL> { static SystemId create() {} };\n"
            )
            with self.assertRaises(AssertionError):
                self.assert_reads_the_tree(root)


if __name__ == "__main__":
    unittest.main()
