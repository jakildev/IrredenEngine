import json
import shlex
import subprocess
import sys
from pathlib import Path

root = Path.cwd()
src = Path(__file__).resolve().parent
tree = Path(sys.argv[1]).resolve()
headers = Path(sys.argv[2]).resolve()
out = Path(sys.argv[3]).resolve()
out.mkdir(exist_ok=True, parents=True)
cmd = next(
    r["command"]
    for r in json.loads((tree / "compile_commands.json").read_text())
    if r["file"].endswith("/fog_reveal_eval_test.cpp")
)
args = shlex.split(cmd.replace(str(root / "engine") + "/", str(headers / "engine") + "/"))
link = shlex.split((tree / "test/CMakeFiles/IrredenEngineTest.dir/link.txt").read_text())
subprocess.run(
    args[: args.index("-o")]
    + [str(src / "rows.cpp"), "-o", str(out / "Rows"), "-Wl,-dead_strip"]
    + [a for a in link[link.index("-o") + 2 :] if "gtest" not in a and "LuaHost" not in a],
    cwd=tree / "test",
    check=True,
)
