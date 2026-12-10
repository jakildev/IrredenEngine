"""lint_cpp_portability.py: the gcc-13-only C++ feature lint.

Hermetic: every scan runs against a temporary git repository holding only the
planted sources; the data file is the real one."""
import importlib.util
import json
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parents[2]
REPO = SCRIPTS.parent
SUBJECT = SCRIPTS / "lint_cpp_portability.py"
DATA = SCRIPTS / "cpp_portability_traps.json"
MATRIX = REPO / "docs/design/cpp-feature-matrix.md"
WORKFLOW = REPO / ".github/workflows/cpp-portability.yml"
if not SUBJECT.is_file():
    print("SKIP: lint_cpp_portability.py subject absent", file=sys.stderr)
    sys.exit(3)

sys.path.insert(0, str(SCRIPTS))
_spec = importlib.util.spec_from_file_location("lint_cpp_portability", SUBJECT)
lint = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(lint)

TRAPS = lint.load_traps(DATA)
SCANNER = lint.Scanner(TRAPS)

HEADER = "Parallel algorithms (`<execution>`, `std::execution::par`)"
CHUNK = "`std::views::chunk`"
FOLD = "`std::ranges::fold_left_first`"
MOVE_ONLY = "`std::move_only_function`"
SQRT = "`constexpr` `std::sqrt` (C++26; a GCC builtin extension today)"
FLOOR = "`constexpr` `<cmath>`: `floor` / `ceil` / `round` / `trunc`"
CLASSIFY = ("`constexpr` `<cmath>`: `fmin` / `fmax` / `copysign` / `isnan` / `isinf` / "
            "`isfinite` / `signbit`")


def features(text):
    return [(line, feature) for line, feature, _ in SCANNER.scan_text(text)]


def git(root, *args):
    subprocess.run(["git", "-C", str(root), "-c", "user.name=t", "-c", "user.email=t@t",
                    *args], check=True, capture_output=True)


class Repo:
    """A temporary git repository the lint is pointed at with `--root`."""

    def __init__(self, files):
        self._tmp = tempfile.TemporaryDirectory()
        self.root = Path(self._tmp.name)
        git(self.root, "init", "-q")
        self.write(files)
        self.commit()

    def write(self, files, track=True):
        for rel, text in files.items():
            path = self.root / rel
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
            if track:
                git(self.root, "add", rel)

    def commit(self):
        git(self.root, "commit", "-q", "--allow-empty", "-m", "c")

    def lint(self, *args, data=DATA):
        r = subprocess.run([sys.executable, str(SUBJECT), "--root", str(self.root),
                            "--data", str(data), *args], capture_output=True, text=True)
        return r.returncode, r.stdout, r.stderr

    def close(self):
        self._tmp.cleanup()


ANCHOR = {"engine/anchor.cpp": "int anchor = 0;\n"}


class Planted(unittest.TestCase):
    """The issue's positive-fire controls, one per pattern class, each through
    the CLI: exit 1 with file, line and feature named."""

    def check_fires(self, rel, text, line, feature):
        repo = Repo({**ANCHOR, rel: text})
        try:
            rc, out, _ = repo.lint()
        finally:
            repo.close()
        self.assertEqual(rc, 1, out)
        self.assertIn(f"{rel}:{line}: {feature}", out)

    def check_clean(self, text, rel="engine/planted.cpp"):
        repo = Repo({**ANCHOR, rel: text})
        try:
            rc, out, err = repo.lint()
        finally:
            repo.close()
        self.assertEqual(rc, 0, out + err)
        self.assertIn("scanned 2 file(s)", out)

    def test_blocked_header(self):
        self.check_fires("engine/a/src/par.cpp", "#include <vector>\n#include <execution>\n",
                         2, HEADER)

    def test_blocked_views_adaptor(self):
        self.check_fires("creations/demos/x/main.cpp",
                         "#include <ranges>\nauto c = std::views::chunk(v, 4);\n", 2, CHUNK)

    def test_blocked_ranges_algorithm(self):
        self.check_fires("test/x_test.cpp",
                         "\n\nauto r = std::ranges::fold_left_first(v, f);\n", 3, FOLD)

    def test_blocked_library_type(self):
        self.check_fires("tools/t.hpp", "std::move_only_function<void()> job;\n", 1, MOVE_ONLY)

    def test_constexpr_math_initializer(self):
        self.check_fires("engine/math/k.hpp", "constexpr float k = IRMath::sqrt(2.0f);\n",
                         1, SQRT)

    def test_the_same_text_in_a_comment_is_clean(self):
        self.check_clean("// #include <execution>\n"
                         "// auto c = std::views::chunk(v, 4);\n"
                         "/* std::ranges::fold_left_first(v, f);\n"
                         "   std::move_only_function<void()> job;\n"
                         "   constexpr float k = IRMath::sqrt(2.0f); */\n"
                         "int x; // clock_cast is missing from Apple clang\n")

    def test_the_same_text_in_a_string_is_clean(self):
        self.check_clean('auto a = "std::views::chunk(v, 4)";\n'
                         'auto b = "escaped \\" std::move_only_function";\n'
                         'auto c = R"x(constexpr float k = IRMath::sqrt(2.0f);)x";\n'
                         "auto d = u8R\"(\n#include <execution>\n)\";\n")

    def test_a_runtime_math_call_is_clean(self):
        self.check_clean("float k = IRMath::sqrt(2.0f);\n"
                         "float f(float x) { return std::sqrt(x) + glm::floor(x); }\n")


class ConstantEvaluation(unittest.TestCase):
    def test_initializer_forms_fire(self):
        self.assertEqual(features("constexpr float a = std::floor(1.5f);\n"), [(1, FLOOR)])
        self.assertEqual(features("constexpr float a{glm::floor(1.5f)};\n"), [(1, FLOOR)])
        self.assertEqual(features("constexpr float a(std::floor(1.5f));\n"), [(1, FLOOR)])
        self.assertEqual(features("constinit float a = std::floor(1.5f);\n"), [(1, FLOOR)])
        self.assertEqual(features("struct S { static constexpr float a = std::sqrt(2.f); };\n"),
                         [(1, SQRT)])
        self.assertEqual(features("constexpr float arr[] = {1.f, std::sqrt(2.f)};\n"),
                         [(1, SQRT)])
        self.assertEqual(features("constexpr decltype(x) a = IRMath::sqrt(2.f);\n"),
                         [(1, SQRT)])
        self.assertEqual(features("[[maybe_unused]] constexpr float a = std::sqrt(2.f);\n"),
                         [(1, SQRT)])

    def test_multiline_initializer_and_static_assert(self):
        text = ("constexpr float k =\n"
                "    1.0f +\n"
                "    IRMath::sqrt(\n"
                "        2.0f);\n"
                "static_assert(\n"
                "    !std::isnan(1.0f),\n"
                "    \"finite\");\n")
        self.assertEqual(features(text), [(3, SQRT), (6, CLASSIFY)])

    def test_constexpr_function_definition_is_clean(self):
        self.assertEqual(features(
            "template <typename T> constexpr auto floor(const T &value) {\n"
            "    return glm::floor(value);\n}\n"
            "constexpr float half(float x) noexcept { return std::sqrt(x); }\n"
            "constexpr float g(float x = std::sqrt(2.f)) { return x; }\n"
            "constexpr auto f(float x) -> float { return std::sqrt(x); }\n"
            "struct S { constexpr S(float x) : v(std::sqrt(x)) {} float v; };\n"
            "constexpr bool operator==(const S &a, const S &b) { return std::fabs(a.v) == 0; }\n"),
            [])

    def test_if_constexpr_is_clean(self):
        self.assertEqual(features(
            "if constexpr (std::is_same_v<T, float>) { return std::sqrt(x); }\n"
            "else if constexpr (N > 2) { y = std::floor(x); }\n"), [])

    def test_constexpr_lambda_initializer_is_clean(self):
        self.assertEqual(features(
            "constexpr auto root = [](float x) { return std::sqrt(x); };\n"
            "constexpr auto g = [](float x) constexpr -> float {\n"
            "    return IRMath::floor(x);\n};\n"), [])

    def test_a_constant_inside_a_lambda_body_still_fires(self):
        self.assertEqual(features(
            "auto f = [] { constexpr float k = std::sqrt(2.f); return k; };\n"), [(1, SQRT)])

    def test_unlisted_namespace_and_function_are_clean(self):
        self.assertEqual(features("constexpr float a = mylib::sqrt(2.f);\n"
                                  "constexpr auto v = IRMath::vec2(1.f, 2.f);\n"
                                  "constexpr auto n = std::size(arr);\n"), [])


class Tokens(unittest.TestCase):
    def test_portable_neighbours_are_clean(self):
        self.assertEqual(features(
            "auto a = std::views::chunk_by(v, eq);\n"
            "auto b = std::ranges::fold_left(v, 0, f);\n"
            "auto c = std::views::zip(v, w);\n"
            "auto d = chunk(world, 3);\n"
            "int adjacent = 0; int stride = views.stride;\n"
            "auto e = std::execution_context;\n"
            "using namespace parallel; auto f = execution::seq;\n"), [])

    def test_qualification_and_spacing_variants_fire(self):
        self.assertEqual(features("auto a = std::ranges::views::chunk(v, 2);\n"
                                  "auto b = std :: views :: slide(v, 2);\n"
                                  "std::atomic<std::shared_ptr<int>> p;\n"
                                  "std::atomic< shared_ptr<int> > q;\n"),
                         [(1, CHUNK), (2, "`std::views::slide`"),
                          (3, "`std::atomic<std::shared_ptr<T>>`"),
                          (4, "`std::atomic<std::shared_ptr<T>>`")])

    def test_header_fires_only_in_an_include_directive(self):
        self.assertEqual(features("#  include  <stdfloat>\n"),
                         [(1, "`<stdfloat>` (`std::float32_t`, `std::float64_t`)")])
        self.assertEqual(features('#include "spanstream"\n'), [(1, "`<spanstream>`")])
        self.assertEqual(features("#if __has_include(<execution>)\n#endif\n"
                                  "#include <execution_policy.hpp>\n"
                                  "/* #include <execution> */\n"), [])

    def test_digit_separator_does_not_hide_a_token(self):
        self.assertEqual(features("int n = 1'000; auto c = std::views::chunk(v, 2);\n"),
                         [(1, CHUNK)])
        self.assertEqual(features("char c = u8'x'; auto d = std::views::chunk(v, 2);\n"),
                         [(1, CHUNK)])


class DataFile(unittest.TestCase):
    def setUp(self):
        self.data = json.loads(DATA.read_text())

    def test_25_unique_entries_with_hosts_and_detections(self):
        names = [f["name"] for f in self.data["features"]]
        self.assertEqual(len(names), 25)
        self.assertEqual(len(set(names)), 25)
        for feature in self.data["features"]:
            with self.subTest(feature=feature["name"]):
                self.assertTrue(feature["fails_on"])
                self.assertTrue(feature["detect"])

    def test_no_baseline_or_suppression(self):
        self.assertEqual(set(self.data), {"description", "scope", "constant_math_namespaces",
                                          "features"})
        self.assertEqual([p.name for p in SCRIPTS.glob("*cpp_portability*baseline*")], [])

    def test_every_detection_alternative_fires(self):
        for feature in self.data["features"]:
            for alt in feature["detect"]:
                (kind, value), = alt.items()
                if kind == "header":
                    samples = [f"#include <{value}>\n"]
                elif kind == "tokens":
                    samples = ["auto x = " + "".join(value.split()) + ";\n"]
                else:
                    samples = [f"constexpr float k = {ns}::{fn}(1.0f);\n"
                               for ns in self.data["constant_math_namespaces"] for fn in value]
                for sample in samples:
                    with self.subTest(sample=sample):
                        self.assertEqual(features(sample), [(1, feature["name"])])

    def check_rejected(self, mutate):
        data = json.loads(DATA.read_text())
        mutate(data)
        with self.assertRaises(lint.DataError):
            lint.Traps(data)

    def test_schema_violations_are_rejected(self):
        self.check_rejected(lambda d: d["features"].append(dict(d["features"][0])))
        self.check_rejected(lambda d: d["features"][0].update(detect=[{"regex": "x"}]))
        self.check_rejected(lambda d: d["features"][0].update(detect=[{"tokens": "std::x"}]))
        self.check_rejected(lambda d: d["features"][0].update(fails_on=[]))
        self.check_rejected(lambda d: d["features"][8]["detect"][0].update(constant_math=["a b"]))
        self.check_rejected(lambda d: d.pop("constant_math_namespaces"))


def matrix_4a_names(text):
    """Section 4a's bullet rows, wrapped lines joined."""
    m = re.search(r"^### 4a\..*?$(.*?)^### ", text, re.M | re.S)
    if not m:
        return []
    rows = []
    for line in m.group(1).splitlines():
        if line.startswith("- "):
            rows.append(line[2:].strip())
        elif rows and line.startswith("  ") and line.strip():
            rows[-1] += " " + line.strip()
    return rows


def disagreement(matrix_names, data_names):
    problems = []
    if len(matrix_names) != len(data_names):
        problems.append(f"section 4a has {len(matrix_names)} rows, the data file "
                        f"{len(data_names)} entries")
    problems += [f"in section 4a only: {n}" for n in matrix_names if n not in data_names]
    problems += [f"in the data file only: {n}" for n in data_names if n not in matrix_names]
    return problems


class MatrixSync(unittest.TestCase):
    def setUp(self):
        self.text = MATRIX.read_text()
        self.names = [f["name"] for f in json.loads(DATA.read_text())["features"]]

    def test_section_4a_and_the_data_file_agree(self):
        self.assertEqual(disagreement(matrix_4a_names(self.text), self.names), [])

    def test_section_4a_points_at_the_data_file(self):
        section = re.search(r"^### 4a\..*?^### ", self.text, re.M | re.S).group(0)
        self.assertIn("scripts/cpp_portability_traps.json", section)

    def test_deleting_a_matrix_row_fails(self):
        mutated = self.text.replace("- `std::views::stride`\n", "", 1)
        self.assertNotEqual(mutated, self.text)
        self.assertTrue(disagreement(matrix_4a_names(mutated), self.names))

    def test_renaming_a_matrix_row_fails(self):
        mutated = self.text.replace("- `std::views::stride`\n", "- `std::views::strides`\n", 1)
        self.assertTrue(disagreement(matrix_4a_names(mutated), self.names))

    def test_renaming_or_deleting_a_data_entry_fails(self):
        matrix = matrix_4a_names(self.text)
        self.assertTrue(disagreement(matrix, self.names[1:]))
        self.assertTrue(disagreement(matrix, [n + " " for n in self.names]))


class Population(unittest.TestCase):
    def test_third_party_untracked_and_out_of_scope_files_are_skipped(self):
        use = "auto c = std::views::chunk(v, 4);\n"
        repo = Repo({**ANCHOR,
                     "engine/job/third_party/lib/x.hpp": use,
                     "creations/third_party/y.cpp": use,
                     "scripts/z.cpp": use,
                     "engine/notes.md": use,
                     "engine/a.glsl": use})
        try:
            repo.write({"engine/untracked.cpp": use}, track=False)
            rc, out, err = repo.lint()
        finally:
            repo.close()
        self.assertEqual(rc, 0, out + err)
        self.assertIn("scanned 1 file(s)", out)

    def test_an_empty_scope_is_a_setup_error(self):
        repo = Repo({"docs/readme.md": "x\n"})
        try:
            rc, _, err = repo.lint()
        finally:
            repo.close()
        self.assertEqual(rc, 2)
        self.assertIn("never a pass", err)

    def test_an_invalid_data_file_is_a_setup_error(self):
        repo = Repo(ANCHOR)
        try:
            bad = repo.root / "bad.json"
            bad.write_text('{"features": []}')
            rc, _, err = repo.lint(data=bad)
        finally:
            repo.close()
        self.assertEqual(rc, 2)
        self.assertIn("invalid data file", err)


class Against(unittest.TestCase):
    def setUp(self):
        self.repo = Repo({**ANCHOR,
                          "engine/old.cpp": "auto c = std::views::chunk(v, 4);\n"})
        self.addCleanup(self.repo.close)

    def test_an_inherited_finding_is_omitted(self):
        rc, out, err = self.repo.lint("--against", "HEAD")
        self.assertEqual(rc, 0, out + err)
        self.assertNotIn("engine/old.cpp", out)
        self.assertIn("1 inherited", err)
        rc, out, _ = self.repo.lint()
        self.assertEqual(rc, 1)
        self.assertIn("engine/old.cpp:1:", out)

    def test_an_added_occurrence_fails_as_introduced(self):
        self.repo.write({"engine/new.cpp": "std::move_only_function<void()> f;\n"})
        rc, out, _ = self.repo.lint("--against", "HEAD")
        self.assertEqual(rc, 1)
        self.assertIn("introduced:\nengine/new.cpp:1: " + MOVE_ONLY, out)
        self.assertNotIn("engine/old.cpp", out)

    def test_a_second_occurrence_in_an_offending_file_is_introduced(self):
        self.repo.write({"engine/old.cpp": "auto c = std::views::chunk(v, 4);\n"
                                           "auto d = std::views::chunk(w, 2);\n"})
        rc, out, _ = self.repo.lint("--against", "HEAD")
        self.assertEqual(rc, 1)
        self.assertIn("engine/old.cpp:2: " + CHUNK, out)

    def test_an_unreadable_ref_is_a_setup_error(self):
        rc, _, err = self.repo.lint("--against", "no-such-ref")
        self.assertEqual(rc, 2)
        self.assertIn("cannot measure no-such-ref", err)


class Workflow(unittest.TestCase):
    def setUp(self):
        if not WORKFLOW.is_file():
            self.fail(f"{WORKFLOW} is missing")
        self.text = WORKFLOW.read_text()

    def test_both_path_blocks_cover_every_scanned_extension_and_the_lint(self):
        blocks = re.findall(r"^    paths:\n((?:      - .*\n)+)", self.text, re.M)
        self.assertEqual(len(blocks), 2)
        wanted = [f"'**{ext}'" for ext in sorted(TRAPS.extensions)] + [
            "'scripts/cpp_portability_traps.json'", "'scripts/lint_cpp_portability.py'",
            "'scripts/lint_comment_refs.py'", "'scripts/ratchet_against.py'",
            "'.github/workflows/cpp-portability.yml'"]
        for block in blocks:
            for entry in wanted:
                self.assertIn(f"      - {entry}\n", block)

    def test_the_run_is_measured_against_the_tree_it_was_built_on(self):
        self.assertIn('against="HEAD^1"', self.text)
        self.assertIn("python3 scripts/lint_cpp_portability.py $RATCHET_ARGS", self.text)


if __name__ == "__main__":
    unittest.main(verbosity=2)
