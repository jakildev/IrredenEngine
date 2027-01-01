"""Build rows.cpp against one engine header tree with the MinGW Release flags.

Usage: build_rows_win.py <release-tree> <header-root> <out-dir> <rows.cpp> [compile|link]

Native-Windows counterpart of build_rows.py: the same flags and support
libraries as the Release test target, read from its generated rule files.
"""

import os
import re
import shlex
import shutil
import subprocess
import sys
from pathlib import Path

root = Path.cwd().as_posix()
tree, headers, out, source = (Path(a).resolve() for a in sys.argv[1:5])
out.mkdir(parents=True, exist_ok=True)
rules = tree / "test/CMakeFiles/IrredenEngineTest.dir"

flags = dict(
    re.findall(r"^(CXX_\w+) = (.*)$", (rules / "flags.make").read_text(), re.M)
)
includes = (rules / "includes_CXX.rsp").read_text()
compile_args = shlex.split(f"{flags['CXX_DEFINES']} {includes} {flags['CXX_FLAGS']}")
compile_args = [
    a.replace(f"{root}/engine/", f"{headers.as_posix()}/engine/") for a in compile_args
]
unused = ("gtest", "LuaHost", "lua_system_dsl")
libs = [
    a
    for a in shlex.split((rules / "linkLibs.rsp").read_text())
    if not any(name in a for name in unused)
]

cxx = "C:/msys64/mingw64/bin/c++.exe"
os.environ["PATH"] = "C:\\msys64\\mingw64\\bin;" + os.environ["PATH"]
obj, exe = out / "rows.o", out / "Rows.exe"
deps = out / "rows.d"
step = sys.argv[5] if len(sys.argv) > 5 else "all"
if step != "link":
    subprocess.run(
        [cxx, *compile_args, "-MD", "-MF", str(deps), "-c", str(source), "-o", str(obj)],
        cwd=tree / "test",
        check=True,
    )
if step == "compile":
    raise SystemExit
subprocess.run(
    [cxx, "-O3", str(obj), "-o", str(exe), "-Wl,--gc-sections", *libs],
    cwd=tree / "test",
    check=True,
)

listing = subprocess.check_output(
    ["C:/msys64/mingw64/bin/objdump.exe", "-p", str(exe)], text=True
)
built = {p.name: p for p in tree.rglob("*.dll") if "CMakeFiles" not in p.parts}
for name in re.findall(r"DLL Name: (\S+)", listing):
    if name in built:
        shutil.copy2(built[name], out / name)
        print("dll", name)

used = {
    m
    for m in re.findall(r"\S*/engine/\S+", deps.read_text().replace("\\\n", " "))
    if "_deps" not in m
}
wrong = [m for m in used if not m.startswith(f"{headers.as_posix()}/engine/")]
print(f"{exe} engine headers {len(used)} outside the arm's tree {len(wrong)}")
if wrong:
    raise SystemExit("\n".join(sorted(wrong)[:10]))
