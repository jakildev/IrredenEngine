#!/usr/bin/env python3
from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
GENERATOR = ROOT / "scripts/lua_api_definitions.py"


def load_generator():
    if not GENERATOR.exists():
        return None
    spec = importlib.util.spec_from_file_location("lua_api_definitions", GENERATOR)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


def node(kind: str, **values):
    return {"kind": kind, **values}


def dump(globals_members: dict) -> dict:
    return {"schema": 1, "globals": node("table", members=globals_members)}


class LuaApiDefinitionsTest(unittest.TestCase):
    def setUp(self):
        self.generator = load_generator()
        self.assertIsNotNone(self.generator, "scripts/lua_api_definitions.py is missing")
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def write_json(self, name: str, value: dict) -> Path:
        path = self.root / name
        path.write_text(json.dumps(value), encoding="utf-8")
        return path

    def sample_dump(self) -> dict:
        return dump(
            {
                "IRAudio": node(
                    "table",
                    members={
                        "playSound": node("function"),
                        "MAX_VOICES": node("integer"),
                        "bad-key": node("string"),
                    },
                ),
                "IREasingFunction": node(
                    "enum", members={"LINEAR_INTERPOLATION": 0, "BOUNCE_EASE_IN_OUT": 30}
                ),
                "vec3": node("usertype", members=["new", "x", "y", "z"]),
            }
        )

    def test_renders_table_enum_usertype_and_non_identifier(self):
        rendered = self.generator.render_definitions(self.sample_dump())
        self.assertIn("function IRAudio.playSound(...) end", rendered["IRAudio.lua"])
        self.assertIn('IRAudio["bad-key"]', rendered["IRAudio.lua"])
        self.assertIn("---@enum IREasingFunction", rendered["IREasingFunction.lua"])
        self.assertIn("---@field x any", rendered["vec3.lua"])
        self.assertIn("function vec3.new(...) end", rendered["vec3.lua"])

    def test_every_plain_table_carries_a_class(self):
        size = node("table", members={"SMALL": node("integer")})
        data = dump({"IRText": node("table", members={"Size": size})})
        lines = self.generator.render_definitions(data)["IRText.lua"].splitlines()
        for name in ("IRText", "IRText.Size"):
            self.assertEqual(lines[lines.index(f"{name} = {{}}") - 1], f"---@class {name}")

    def test_baseline_emits_only_added_names(self):
        current = self.sample_dump()
        baseline = self.sample_dump()
        current["globals"]["members"]["IRAudio"]["members"]["stopSound"] = node("function")
        rendered = self.generator.render_definitions(current, baseline)
        self.assertEqual(set(rendered), {"IRAudio.lua"})
        self.assertIn("stopSound", rendered["IRAudio.lua"])
        self.assertNotIn("playSound", rendered["IRAudio.lua"])

    def test_function_docs_precede_their_function(self):
        tables: dict = {"IRText": node("table", members={"loadFont": node("function")})}
        for name in self.generator.FUNCTION_DOCS:
            table, function = name.split(".")
            tables.setdefault(table, node("table", members={}))["members"][function] = node(
                "function"
            )
        rendered = self.generator.render_definitions(dump(tables))
        lines = rendered["IRText.lua"].splitlines()
        for name in ("IRText.measure", "IRText.measureCaption"):
            function = lines.index(f"function {name}(...) end")
            docs = [f"--- {text}".rstrip() for text in self.generator.FUNCTION_DOCS[name]]
            self.assertEqual(lines[function - len(docs) : function], docs)
        self.assertEqual(lines[lines.index("function IRText.loadFont(...) end") - 1], "")
        self.assertEqual(self.generator.stale_function_docs(rendered), [])

    def test_docs_for_an_unbound_function_are_reported(self):
        rendered = self.generator.render_definitions(self.sample_dump())
        self.assertEqual(
            self.generator.stale_function_docs(rendered),
            [
                f"documented function is not in the dump: {name}"
                for name in sorted(self.generator.FUNCTION_DOCS)
            ],
        )

    def test_generate_then_check_passes(self):
        dump_path = self.write_json("dump.json", self.sample_dump())
        out = self.root / "defs"
        luarc = self.write_json(
            "luarc.json", {"workspace": {"library": [out.as_posix()]}, "diagnostics": {}}
        )
        self.assertEqual(
            subprocess.run(
                [sys.executable, GENERATOR, dump_path, "--out", out], check=False
            ).returncode,
            0,
        )
        result = subprocess.run(
            [
                sys.executable,
                GENERATOR,
                dump_path,
                "--out",
                out,
                "--check",
                "--luarc",
                luarc,
            ],
            check=False,
        )
        self.assertEqual(result.returncode, 0)

    def test_generate_preserves_hand_written_lua(self):
        dump_path = self.write_json("dump.json", self.sample_dump())
        out = self.root / "defs"
        out.mkdir()
        hand_written = out / "main.lua"
        hand_written.write_text("---@meta\n\nreturn {}\n", encoding="utf-8")
        stale_generated = out / "stale.lua"
        stale_generated.write_text(
            f"---@meta\n{self.generator.GENERATED_MARKER}\n\nstale = {{}}\n",
            encoding="utf-8",
        )

        result = subprocess.run(
            [sys.executable, GENERATOR, dump_path, "--out", out], check=False
        )

        self.assertEqual(result.returncode, 0)
        self.assertEqual(hand_written.read_text(encoding="utf-8"), "---@meta\n\nreturn {}\n")
        self.assertFalse(stale_generated.exists())

    def test_check_ignores_hand_written_meta_file(self):
        dump_path = self.write_json("dump.json", self.sample_dump())
        out = self.root / "defs"
        luarc = self.write_json(
            "luarc.json", {"workspace": {"library": [out.as_posix()]}, "diagnostics": {}}
        )
        subprocess.run(
            [sys.executable, GENERATOR, dump_path, "--out", out], check=True
        )
        (out / "hand_written.lua").write_text(
            "---@meta\n\nHandWritten = {}\n", encoding="utf-8"
        )

        result = subprocess.run(
            [
                sys.executable,
                GENERATOR,
                dump_path,
                "--out",
                out,
                "--check",
                "--luarc",
                luarc,
            ],
            check=False,
        )

        self.assertEqual(result.returncode, 0)

    def test_generate_refuses_hand_written_meta_name_collision(self):
        dump_path = self.write_json("dump.json", self.sample_dump())
        out = self.root / "defs"
        out.mkdir()
        hand_written = out / "IRAudio.lua"
        hand_written.write_text("---@meta\n\nIRAudio = {}\n", encoding="utf-8")

        result = subprocess.run(
            [sys.executable, GENERATOR, dump_path, "--out", out],
            capture_output=True,
            text=True,
            check=False,
        )

        self.assertEqual(result.returncode, 2)
        self.assertIn("refusing to overwrite non-generated Lua file", result.stderr)
        self.assertEqual(
            hand_written.read_text(encoding="utf-8"), "---@meta\n\nIRAudio = {}\n"
        )

    def test_check_fails_after_binding_is_added(self):
        original = self.sample_dump()
        changed = self.sample_dump()
        changed["globals"]["members"]["IRAudio"]["members"]["probeName"] = node("function")
        original_path = self.write_json("original.json", original)
        changed_path = self.write_json("changed.json", changed)
        out = self.root / "defs"
        luarc = self.write_json(
            "luarc.json", {"workspace": {"library": [out.as_posix()]}, "diagnostics": {}}
        )
        subprocess.run(
            [sys.executable, GENERATOR, original_path, "--out", out], check=True
        )
        result = subprocess.run(
            [
                sys.executable,
                GENERATOR,
                changed_path,
                "--out",
                out,
                "--check",
                "--luarc",
                luarc,
            ],
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(result.returncode, 1)
        self.assertIn("IRAudio.lua", result.stderr)

    def test_check_fails_on_extra_output(self):
        dump_path = self.write_json("dump.json", self.sample_dump())
        out = self.root / "defs"
        out.mkdir()
        (out / "stale.lua").write_text(
            f"---@meta\n{self.generator.GENERATED_MARKER}\n\nstale = {{}}\n",
            encoding="utf-8",
        )
        luarc = self.write_json(
            "luarc.json", {"workspace": {"library": [out.as_posix()]}, "diagnostics": {}}
        )
        result = subprocess.run(
            [
                sys.executable,
                GENERATOR,
                dump_path,
                "--out",
                out,
                "--check",
                "--luarc",
                luarc,
            ],
            check=False,
        )
        self.assertEqual(result.returncode, 1)

    def test_check_rejects_diagnostics_globals(self):
        dump_path = self.write_json("dump.json", dump({}))
        out = self.root / "defs"
        out.mkdir()
        luarc = self.write_json(
            "luarc.json",
            {
                "workspace": {"library": [out.as_posix()]},
                "diagnostics": {"globals": ["IRAudio"]},
            },
        )
        result = subprocess.run(
            [
                sys.executable,
                GENERATOR,
                dump_path,
                "--out",
                out,
                "--check",
                "--luarc",
                luarc,
            ],
            check=False,
        )
        self.assertEqual(result.returncode, 1)

    def test_check_rejects_flat_diagnostics_globals(self):
        dump_path = self.write_json("dump.json", dump({}))
        out = self.root / "defs"
        out.mkdir()
        luarc = self.write_json(
            "luarc.json",
            {
                "workspace.library": [out.as_posix()],
                "diagnostics.globals": ["IRAudio"],
            },
        )
        result = subprocess.run(
            [
                sys.executable,
                GENERATOR,
                dump_path,
                "--out",
                out,
                "--check",
                "--luarc",
                luarc,
            ],
            check=False,
        )
        self.assertEqual(result.returncode, 1)

    def test_invalid_schema_is_rejected(self):
        path = self.write_json("dump.json", {"schema": 9, "globals": {}})
        result = subprocess.run(
            [sys.executable, GENERATOR, path, "--out", self.root / "defs"],
            check=False,
        )
        self.assertEqual(result.returncode, 2)

    def test_binder_ratchet_requires_exact_function_call_and_header(self):
        repo = self.root / "repo"
        include = repo / "engine/script/include/irreden/script"
        prefabs = repo / "engine/prefabs/irreden/test/components"
        include.mkdir(parents=True)
        prefabs.mkdir(parents=True)
        (include / "bind.hpp").write_text(
            "inline void bindFile(\n    LuaScript &script\n) {}\n", encoding="utf-8"
        )
        header = prefabs / "component_probe_lua.hpp"
        header.write_text("probe", encoding="utf-8")
        source = repo / "dump.cpp"
        source.write_text(
            'constexpr auto inventory = "bindFile()";\nvoid run() { bindFiles(); }\n',
            encoding="utf-8",
        )
        missing = self.generator.missing_binders(repo, source)
        self.assertTrue(any("bindFile" in item for item in missing))
        self.assertTrue(any("component_probe_lua.hpp" in item for item in missing))

    def test_prefab_binder_outside_the_lua_suffix_is_reported(self):
        repo = self.root / "repo"
        prefabs = repo / "engine/prefabs/irreden/test"
        prefabs.mkdir(parents=True)
        header = prefabs / "lua_probe_namespace.hpp"
        binder = "inline void bindProbeNamespace(LuaScript &script) {}\n"
        header.write_text(binder, encoding="utf-8")
        (prefabs / "probe_math.hpp").write_text(
            "// Called by a binder that takes a LuaScript &.\nint probe();\n",
            encoding="utf-8",
        )
        source = repo / "dump.cpp"
        include = "#include <irreden/test/lua_probe_namespace.hpp>\n"
        uncalled = "binder function not called by dump target: bindProbeNamespace"
        unincluded = (
            "binding header not included by dump target: "
            "engine/prefabs/irreden/test/lua_probe_namespace.hpp"
        )
        for text, expected in (
            ("void run() {}\n", [uncalled, unincluded]),
            (f"{include}void run() {{}}\n", [uncalled]),
            (f"{include}void run() {{ bindProbeNamespace(script); }}\n", []),
        ):
            with self.subTest(source=text):
                source.write_text(text, encoding="utf-8")
                self.assertEqual(self.generator.missing_binders(repo, source), expected)

        # Each pair of literals around the binder must not read as one literal.
        source.write_text("void run() {}\n", encoding="utf-8")
        for before, after in (
            ("constexpr int kLimit = 10'000;", "constexpr char kMark = 'x';"),
            ("constexpr int kMask = 0xFF'FFu;", "constexpr char kMark = 'x';"),
            ("constexpr auto kQuote = u8'\"';", 'constexpr auto kLabel = "label";'),
            ("constexpr auto kQuote = L'\"';", 'constexpr auto kLabel = "label";'),
            (
                "inline int q(int c) { switch (c) { case'\"': return 1; } return 0; }",
                'constexpr auto kLabel = "label";',
            ),
            ('constexpr auto kText = R"x(a " b)x";', 'constexpr auto kLabel = "label";'),
        ):
            with self.subTest(before=before):
                header.write_text(f"{before}\n{binder}{after}\n", encoding="utf-8")
                self.assertEqual(
                    self.generator.missing_binders(repo, source), [uncalled, unincluded]
                )

    def test_real_dump_target_covers_binder_inventory(self):
        source = ROOT / "engine/script/src/lua_api_dump_main.cpp"
        self.assertEqual(self.generator.missing_binders(ROOT, source), [])


if __name__ == "__main__":
    unittest.main()
