"""Keep shader buffer bindings synchronized with the C++ slot table."""

import collections
import json
import re
import tempfile
import unittest
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SLOT_HEADER = ROOT / "engine/render/include/irreden/render/gpu_binding_slots.hpp"
SHADER_ROOT = ROOT / "engine/render/src/shaders"
MANIFEST = Path(__file__).with_name("render_binding_slots.json")

CONSTANT_NAME = re.compile(r"\bkBufferIndex_[A-Za-z0-9_]+\b")
CONSTANT_DECLARATION = re.compile(
    r"\bconstexpr\s+std::uint32_t\s+(kBufferIndex_[A-Za-z0-9_]+)\s*=\s*([^;]+);"
)
GLSL_BLOCK = re.compile(
    r"\blayout\s*\((?P<layout>[^)]*)\)\s*"
    r"(?:(?:readonly|writeonly|coherent|restrict|volatile)\s+)*"
    r"(?:uniform|buffer)\s+(?P<name>[A-Za-z_]\w*)\s*\{",
    re.S,
)
BINDING_EXPRESSION = re.compile(r"\bbinding\s*=\s*([^,]+?)(?=\s*(?:,|$))")
METAL_BUFFER = re.compile(
    r"\b(?P<name>[A-Za-z_]\w*)\s*(?:\[[^\]]*\]\s*)?"
    r"\[\[\s*buffer\s*\(\s*(?P<slot>.*?)\s*\)\s*\]\]",
    re.S,
)
PREPROCESSOR_DEFINE = re.compile(
    r"^\s*#\s*define\s+(?P<name>[A-Za-z_]\w*)\s+(?P<value>[^\r\n]+?)\s*$",
    re.M,
)


class BindingSlotError(RuntimeError):
    pass


@dataclass(frozen=True, order=True)
class Binding:
    backend: str
    path: str
    name: str
    slot: int

    @property
    def identity(self):
        return (self.backend, self.path, self.name)


def strip_comments(source):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", source, flags=re.S)


def parse_constants(source):
    source = strip_comments(source)
    names = re.findall(r"\bconstexpr\s+std::uint32_t\s+(kBufferIndex_[A-Za-z0-9_]+)\s*=", source)
    declarations = CONSTANT_DECLARATION.findall(source)
    declared_names = [name for name, _ in declarations]
    if collections.Counter(names) != collections.Counter(declared_names):
        missing = sorted(set(names) - set(declared_names))
        raise BindingSlotError("unsupported kBufferIndex declaration(s): " + ", ".join(missing))
    if len(declared_names) != len(set(declared_names)):
        duplicates = sorted(
            name for name, count in collections.Counter(declared_names).items() if count > 1
        )
        raise BindingSlotError("duplicate constants: " + ", ".join(duplicates))

    expressions = {name: expression.strip() for name, expression in declarations}
    resolved = {}
    resolving = []

    def resolve(name):
        if name in resolved:
            return resolved[name]
        if name not in expressions:
            raise BindingSlotError(f"missing constant target: {name}")
        if name in resolving:
            cycle = " -> ".join(resolving[resolving.index(name) :] + [name])
            raise BindingSlotError(f"constant alias cycle: {cycle}")
        resolving.append(name)
        expression = expressions[name]
        if expression.isdecimal():
            value = int(expression)
        elif CONSTANT_NAME.fullmatch(expression):
            value = resolve(expression)
        else:
            raise BindingSlotError(f"unsupported expression for {name}: {expression}")
        resolving.pop()
        resolved[name] = value
        return value

    for name in expressions:
        resolve(name)
    return resolved


def parse_defines(source):
    return {
        match.group("name"): match.group("value")
        for match in PREPROCESSOR_DEFINE.finditer(strip_comments(source))
    }


def resolve_shader_slot(expression, definitions, context):
    resolving = []

    def resolve(value):
        if value.isdecimal():
            return int(value)
        if not re.fullmatch(r"[A-Za-z_]\w*", value):
            raise BindingSlotError(f"{context}: unsupported binding expression {value}")
        if value not in definitions:
            raise BindingSlotError(f"{context}: unresolved binding expression {value}")
        if value in resolving:
            cycle = " -> ".join(resolving[resolving.index(value) :] + [value])
            raise BindingSlotError(f"{context}: binding define cycle {cycle}")
        resolving.append(value)
        result = resolve(definitions[value])
        resolving.pop()
        return result

    return resolve(expression)


def extract_glsl(source, relative_path):
    bindings = []
    symbolic_blocks = []
    for match in GLSL_BLOCK.finditer(strip_comments(source)):
        expression = BINDING_EXPRESSION.search(match.group("layout"))
        context = f"glsl {relative_path} {match.group('name')}"
        if expression is None:
            raise BindingSlotError(f"{context}: missing binding expression")
        value = expression.group(1).strip()
        if value.isdecimal():
            bindings.append(Binding("glsl", relative_path, match.group("name"), int(value)))
        elif re.fullmatch(r"[A-Za-z_]\w*", value):
            symbolic_blocks.append((value, match.group("name")))
        else:
            resolve_shader_slot(value, {}, context)
    return bindings, symbolic_blocks


def extract_metal(source, relative_path):
    definitions = parse_defines(source)
    return [
        Binding(
            "metal",
            relative_path,
            match.group("name"),
            resolve_shader_slot(
                match.group("slot").strip(),
                definitions,
                f"metal {relative_path} {match.group('name')}",
            ),
        )
        for match in METAL_BUFFER.finditer(strip_comments(source))
    ]


def extract_bindings(shader_root, root):
    bindings = []
    glsl_sources = {
        path: path.read_text(encoding="utf-8") for path in sorted(shader_root.rglob("*.glsl"))
    }
    symbolic_blocks = collections.defaultdict(set)
    for path, source in glsl_sources.items():
        relative_path = path.relative_to(root).as_posix()
        literal_bindings, symbolic = extract_glsl(source, relative_path)
        bindings.extend(literal_bindings)
        for macro, block_name in symbolic:
            symbolic_blocks[macro].add(block_name)

    for macro, block_names in sorted(symbolic_blocks.items()):
        found = False
        for path, source in glsl_sources.items():
            definitions = parse_defines(source)
            if macro not in definitions:
                continue
            found = True
            relative_path = path.relative_to(root).as_posix()
            for block_name in sorted(block_names):
                bindings.append(
                    Binding(
                        "glsl",
                        relative_path,
                        block_name,
                        resolve_shader_slot(
                            definitions[macro],
                            definitions,
                            f"glsl {relative_path} {block_name}",
                        ),
                    )
                )
        if not found:
            names = ", ".join(sorted(block_names))
            raise BindingSlotError(
                f"glsl {names}: unresolved binding expression {macro}; no #define found"
            )

    for path in sorted(shader_root.rglob("*.metal")):
        bindings.extend(
            extract_metal(path.read_text(encoding="utf-8"), path.relative_to(root).as_posix())
        )
    return bindings


def load_manifest(path):
    try:
        rows = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise BindingSlotError(f"cannot read manifest {path}: {error}") from error
    if not isinstance(rows, list):
        raise BindingSlotError("manifest root must be a list")
    required = {"backend", "path", "name", "constant"}
    normalized = []
    for index, row in enumerate(rows):
        if not isinstance(row, dict) or set(row) != required:
            raise BindingSlotError(f"manifest row {index} must have exactly {sorted(required)}")
        normalized.append(row)
    if normalized != sorted(
        normalized,
        key=lambda row: (row["backend"], row["path"], row["name"], row["constant"]),
    ):
        raise BindingSlotError("manifest rows are not sorted")
    return normalized


def check_bindings(slot_header, shader_root, manifest_path, root):
    constants = parse_constants(slot_header.read_text(encoding="utf-8"))
    extracted = extract_bindings(shader_root, root)
    rows = load_manifest(manifest_path)
    manifest_by_identity = collections.defaultdict(list)
    for row in rows:
        constant = row["constant"]
        if constant not in constants:
            raise BindingSlotError(
                f"{row['backend']} {row['path']} {row['name']}: unknown constant {constant}"
            )
        identity = (row["backend"], row["path"], row["name"])
        manifest_by_identity[identity].append((constant, constants[constant]))

    extracted_by_identity = collections.defaultdict(list)
    for binding in extracted:
        extracted_by_identity[binding.identity].append(binding.slot)

    errors = []
    for identity in sorted(set(extracted_by_identity) | set(manifest_by_identity)):
        backend, path, name = identity
        observed = sorted(extracted_by_identity.get(identity, []))
        expected_rows = manifest_by_identity.get(identity, [])
        expected = sorted(value for _, value in expected_rows)
        if not expected_rows:
            errors.append(f"{backend} {path} {name}: unmapped binding literal(s) {observed}")
        elif not observed:
            constants_text = ", ".join(name for name, _ in expected_rows)
            errors.append(f"{backend} {path} {name}: stale manifest record(s) {constants_text}")
        elif observed != expected:
            mappings = ", ".join(f"{name}={value}" for name, value in expected_rows)
            errors.append(
                f"{backend} {path} {name}: shader literal(s) {observed}; "
                f"resolved constant(s) {mappings}"
            )
    if errors:
        raise BindingSlotError("\n".join(errors))
    counts = collections.Counter(binding.backend for binding in extracted)
    return counts["glsl"], counts["metal"], len(constants)


class RenderBindingSlotsTest(unittest.TestCase):
    def make_fixture(self, glsl_slot=3, metal_slot=4, extra_glsl="", constant="kBufferIndex_Alias"):
        temporary = tempfile.TemporaryDirectory()
        root = Path(temporary.name)
        shader_root = root / "shaders"
        shader_root.mkdir()
        header = root / "slots.hpp"
        header.write_text(
            "constexpr std::uint32_t kBufferIndex_Frame = 3;\n"
            "constexpr std::uint32_t kBufferIndex_Alias = kBufferIndex_Frame;\n"
            "constexpr std::uint32_t kBufferIndex_Data = 4;\n",
            encoding="utf-8",
        )
        (shader_root / "fixture.glsl").write_text(
            f"layout(std140, binding = {glsl_slot}) uniform FrameBlock {{ vec4 value; }};\n"
            f"{extra_glsl}\n",
            encoding="utf-8",
        )
        (shader_root / "fixture.metal").write_text(
            f"kernel void fixture(constant float4& data [[buffer({metal_slot})]]) {{}}\n",
            encoding="utf-8",
        )
        manifest = root / "manifest.json"
        manifest.write_text(
            json.dumps(
                [
                    {
                        "backend": "glsl",
                        "path": "shaders/fixture.glsl",
                        "name": "FrameBlock",
                        "constant": constant,
                    },
                    {
                        "backend": "metal",
                        "path": "shaders/fixture.metal",
                        "name": "data",
                        "constant": "kBufferIndex_Data",
                    },
                ],
                indent=2,
            )
            + "\n",
            encoding="utf-8",
        )
        return temporary, root, header, shader_root, manifest

    def test_production_inventory(self):
        glsl, metal, constants = check_bindings(SLOT_HEADER, SHADER_ROOT, MANIFEST, ROOT)
        self.assertGreater(glsl, 0)
        self.assertGreater(metal, 0)
        self.assertGreater(constants, 0)
        print(
            f"Binding slots checked: GLSL={glsl} Metal={metal} constants={constants} "
            "unaccounted=0 stale=0 mismatched=0"
        )

    def test_alias_resolves_to_target_slot(self):
        temporary, root, header, shaders, manifest = self.make_fixture()
        with temporary:
            self.assertEqual(check_bindings(header, shaders, manifest, root), (1, 1, 3))

    def test_production_inventory_maps_every_alias(self):
        header_source = SLOT_HEADER.read_text(encoding="utf-8")
        declarations = CONSTANT_DECLARATION.findall(header_source)
        aliases = {
            name for name, expression in declarations if CONSTANT_NAME.fullmatch(expression.strip())
        }
        mapped = {row["constant"] for row in load_manifest(MANIFEST)}
        self.assertEqual(aliases - mapped, set())
        for name in sorted(aliases):
            mutated = re.sub(
                rf"({re.escape(name)}\s*=\s*)[^;]+;",
                r"\g<1>99;",
                header_source,
                count=1,
            )
            with self.subTest(alias=name), tempfile.TemporaryDirectory() as directory:
                header = Path(directory) / "slots.hpp"
                header.write_text(mutated, encoding="utf-8")
                with self.assertRaises(BindingSlotError):
                    check_bindings(header, SHADER_ROOT, MANIFEST, ROOT)

    def test_glsl_literal_mismatch_names_both_values(self):
        temporary, root, header, shaders, manifest = self.make_fixture(glsl_slot=2)
        with (
            temporary,
            self.assertRaisesRegex(
                BindingSlotError, r"FrameBlock: shader literal\(s\) \[2\].*kBufferIndex_Alias=3"
            ),
        ):
            check_bindings(header, shaders, manifest, root)

    def test_unmapped_glsl_block_fails(self):
        extra = "layout(binding = 7) buffer NewBlock { uint value; };"
        temporary, root, header, shaders, manifest = self.make_fixture(extra_glsl=extra)
        with (
            temporary,
            self.assertRaisesRegex(
                BindingSlotError, r"NewBlock: unmapped binding literal\(s\) \[7\]"
            ),
        ):
            check_bindings(header, shaders, manifest, root)

    def test_metal_literal_mismatch_names_both_values(self):
        temporary, root, header, shaders, manifest = self.make_fixture(metal_slot=5)
        with (
            temporary,
            self.assertRaisesRegex(
                BindingSlotError, r"data: shader literal\(s\) \[5\].*kBufferIndex_Data=4"
            ),
        ):
            check_bindings(header, shaders, manifest, root)

    def test_unresolved_glsl_binding_fails(self):
        temporary, root, header, shaders, manifest = self.make_fixture(glsl_slot="IR_UNKNOWN_SLOT")
        with (
            temporary,
            self.assertRaisesRegex(
                BindingSlotError, r"FrameBlock: unresolved binding expression IR_UNKNOWN_SLOT"
            ),
        ):
            check_bindings(header, shaders, manifest, root)

    def test_unresolved_metal_binding_fails(self):
        temporary, root, header, shaders, manifest = self.make_fixture(metal_slot="kProbeSlot")
        with (
            temporary,
            self.assertRaisesRegex(
                BindingSlotError, r"data: unresolved binding expression kProbeSlot"
            ),
        ):
            check_bindings(header, shaders, manifest, root)

    def test_unsupported_glsl_binding_expression_fails(self):
        temporary, root, header, shaders, manifest = self.make_fixture(glsl_slot="3 + 1")
        with (
            temporary,
            self.assertRaisesRegex(
                BindingSlotError, r"FrameBlock: unsupported binding expression 3 \+ 1"
            ),
        ):
            check_bindings(header, shaders, manifest, root)

    def test_unsupported_glsl_define_expression_fails(self):
        extra = (
            "#define IR_PROBE_SLOT 3 + 1\n"
            "layout(binding = IR_PROBE_SLOT) uniform ProbeBlock { vec4 value; };"
        )
        temporary, root, header, shaders, manifest = self.make_fixture(extra_glsl=extra)
        with (
            temporary,
            self.assertRaisesRegex(
                BindingSlotError, r"ProbeBlock: unsupported binding expression 3 \+ 1"
            ),
        ):
            check_bindings(header, shaders, manifest, root)

    def test_unsupported_metal_binding_expression_fails(self):
        temporary, root, header, shaders, manifest = self.make_fixture(metal_slot="(4)")
        with (
            temporary,
            self.assertRaisesRegex(
                BindingSlotError, r"data: unsupported binding expression \(4\)"
            ),
        ):
            check_bindings(header, shaders, manifest, root)

    def test_stale_manifest_record_fails(self):
        temporary, root, header, shaders, manifest = self.make_fixture()
        rows = load_manifest(manifest)
        rows.append(
            {
                "backend": "metal",
                "path": "shaders/fixture.metal",
                "name": "stale",
                "constant": "kBufferIndex_Data",
            }
        )
        rows.sort(
            key=lambda row: (
                row["backend"],
                row["path"],
                row["name"],
                row["constant"],
            )
        )
        manifest.write_text(
            json.dumps(rows, indent=2) + "\n",
            encoding="utf-8",
        )
        with (
            temporary,
            self.assertRaisesRegex(
                BindingSlotError, r"stale: stale manifest record\(s\) kBufferIndex_Data"
            ),
        ):
            check_bindings(header, shaders, manifest, root)


def main():
    unittest.main()


if __name__ == "__main__":
    main()
