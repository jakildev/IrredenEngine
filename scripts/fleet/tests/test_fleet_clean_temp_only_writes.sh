#!/usr/bin/env bash
# fleet-clean --temp-only: a write to an item while it is being judged keeps it.
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
source "$(dirname "$0")/lib_preflight.sh"
source "$(dirname "$0")/lib_assert.sh"
CLEAN="$SCRIPT_DIR/fleet-clean"
DISPATCHER="$SCRIPT_DIR/fleet-dispatcher"
HELPER="$SCRIPT_DIR/fleet_dispatch_scratch.py"
for subject in "$CLEAN" "$DISPATCHER"; do
    [[ -f "$subject" ]] || { echo "SKIP: $subject absent" >&2; exit 3; }
done
source "$(dirname "$0")/lib_temp_only.sh"

echo "T8: a write between the last look and the move"
# The dispatch knows every entry, so only what it writes can keep one. The
# wrapped python3 makes the write as the move starts.
rm -rf "$FLEET_STATE_DIR"/scratch-inventory "$RECORDS"/*.json
cmake_build "$TS/late/session/build"
cmake_build "$TS/late-entry"
echo x > "$TS/late-file"
git -C "$ENGINE" worktree add -q --detach "$TS/late-wt"
cmake_build "$TS/late-wt/build"
mkdir "$TS/fleet-pool-3" "$TS/late-idle"
echo keep > "$TS/late/session/keep"
sleep 1
began pool-6 "$(date +%s)"
sleep 1
echo now > "$TS/late/session/keep"
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
if [[ "\$2" == aside ]]; then
    path=""
    for ((n = 1; n < \$#; n++)); do
        [[ "\${!n}" != --path ]] || { n=\$((n + 1)); path="\${!n}"; }
    done
    case "\$path" in
        */session/build | */late-entry) echo late >> "\$path/CMakeCache.txt" ;;
        */late-wt) echo late >> "\$path/build/CMakeCache.txt" ;;
        */late-file) echo late >> "\$path" ;;
        */fleet-pool-3) echo '{}' > "$HOME/.fleet/reservations/pool-3.json" ;;
    esac
fi
exec "$real_python" "\$@"
PY
chmod +x "$root/bin/python3"
mkdir -p "$HOME/.fleet/reservations"
PATH="$root/bin:$PATH" clean --apply
assert_eq "$rc" 0 "T8 skips are not failures"
for f in late/session/build/CMakeCache.txt late-entry/CMakeCache.txt late-file late-wt/build/CMakeCache.txt; do
    assert_contains "$(cat "$TS/$f" 2>/dev/null)" "late" "T8 the write in $f is still there"
done
for f in late/session/build late-entry late-file late-wt; do
    assert_contains "$out" "$TS/$f (changed since discovery: written since discovery)" "T8 $f was put back, and says why"
done
assert_contains "$(git -C "$ENGINE" worktree list)" "tmp/late-wt " "T8 the worktree is registered where it was"
exists "$TS/fleet-pool-3" "T8 the scratch dir of a pane that turned busy is put back"
assert_contains "$out" "fleet-pool-3 (changed since discovery: busy: reserved)" "T8 and says why"
gone "$TS/late-idle" "T8 the entry nobody wrote to goes"
assert_eq "$(find "$TS" -name '.fleet-clean-aside*')" "" "T8 no aside dir is left"
rm -f "$root/bin/python3" "$HOME/.fleet/reservations/pool-3.json"
ended pool-6

# A write that restores the modification time, or is to an attribute or the
# access list, shows in the change time alone, and the move sets that. Each pass
# writes to every item at one point:
#   start  before the helper looks at the item
#   move   after its last look, as the rename begins
#   wait   on the moved item, before the helper asks its watch a last time
#   after  once the helper is done
#   walk   as the last look starts to walk what is in the item
#   last   before the last look's last check, which is of the item itself
cat > "$root/hidden.py" <<'PY'
import os, runpy, subprocess, sys, time
rename, run, sleep = os.rename, subprocess.run, time.sleep
def write(item, path):
    kind = os.path.basename(item)
    if kind == "build":
        kind = "attr-build" if "attr-nest" in item else "less"
    if kind == "child":
        path = os.path.join(path, "extra")
    before = os.lstat(path)
    if kind in ("copy", "child"):
        run(["cp", "-p", os.environ["COPY_FROM"], path], check=True)
    elif kind == "append":
        with open(path, "a") as f:
            f.write("late\n")
        os.utime(path, ns=(before.st_atime_ns, before.st_mtime_ns))
    elif kind == "less":
        os.unlink(os.path.join(path, "extra"))
        os.utime(path, ns=(before.st_atime_ns, before.st_mtime_ns))
    elif kind in ("mode", "wt-mode"):
        os.chmod(path, 0o700)
    elif kind == "same":
        with open(path, "r+") as f:
            f.write("old\n")
        os.utime(path, ns=(before.st_atime_ns, before.st_mtime_ns))
    elif kind.startswith("attr-"):
        if hasattr(os, "setxattr"):
            os.setxattr(path, "user.late", b"late", follow_symlinks=False)
        else:
            run(["xattr", "-s", "-w", "user.late", "late", path], check=True)
    elif kind.startswith("acl-"):
        run(["chmod", "+a", "everyone allow read", path], check=True)
    if kind in ("copy", "child", "append", "less", "same") or kind.startswith(("attr-", "acl-")):
        assert os.lstat(path).st_mtime_ns == before.st_mtime_ns, path
def renamed(path, target):
    write(item, path)
    rename(path, target)
def launched(argv, **options):
    if "move" in argv:
        write(item, argv[-2])
    return run(argv, **options)
def waited(seconds):
    write(item, target)
    sleep(seconds)
at = os.environ["WRITE_AT"]
if sys.argv[1] == "late":   # late <moved item>: the first call for each writes
    try:
        os.rename(sys.argv[2] + ".item", sys.argv[2] + ".written")
    except FileNotFoundError:
        sys.exit()
    with open(sys.argv[2] + ".written") as f:
        write(f.read(), sys.argv[3])
    sys.exit()
item, target = (sys.argv[sys.argv.index(option) + 1] for option in ("--path", "--to"))
if at == "start":
    write(item, item)
elif at == "move":
    os.rename, subprocess.run = renamed, launched
elif at == "wait":
    time.sleep = waited
else:
    with open(os.path.join(os.environ["LATE"], os.path.basename(target) + ".item"), "w") as f:
        f.write(item)
del sys.argv[0]
sys.path.insert(0, os.path.dirname(sys.argv[0]))
runpy.run_path(sys.argv[0], run_name="__main__")
PY
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
source "$root/late.sh"
[[ "\${2:-}" == aside ]] || exec "$real_python" "\$@"
"$real_python" "$root/hidden.py" "\$@"
status=\$?
[[ "\$WRITE_AT" != after ]] || late "\$*" >&2
exit "\$status"
PY
# late <arguments> — write to the moved item that <arguments> name, if any.
cat > "$root/late.sh" <<LATE
late() {
    [[ "\$1" =~ (/[^ ]*/\.fleet-clean-aside\.[^/ ]+/([0-9]+)) ]] || return 0
    "$real_python" "$root/hidden.py" late "$root/late/\${BASH_REMATCH[2]}" "\${BASH_REMATCH[1]}"
}
LATE
cat > "$root/bin/find" <<FIND
#!/usr/bin/env bash
source "$root/late.sh"
[[ "\$WRITE_AT \$*" != walk*" -mindepth 1 "* ]] || late "\$*" >&2
exec "$(command -v find)" "\$@"
FIND
cat > "$root/bin/stat" <<STAT
#!/usr/bin/env bash
source "$root/late.sh"
[[ "\$WRITE_AT \$*" != last*" %.9Z "* ]] || late "\$*" >&2
exec "$(command -v stat)" "\$@"
STAT
chmod +x "$root/bin"/*
attribute() {
    if [[ "$OSTYPE" == darwin* ]]; then xattr -p user.late "$1" 2>/dev/null; return; fi
    "$real_python" -c 'import os, sys; print(os.getxattr(sys.argv[1], "user.late").decode())' "$1" 2>/dev/null
}
hidden=(same)
case "$OSTYPE" in
    darwin*) hidden+=(attr-file attr-dir attr-link attr-nest/build attr-wt acl-file acl-dir) ;;
    linux*)
        # Not every filesystem takes user attributes; a symbolic link never does.
        if "$real_python" -c 'import os, sys; os.setxattr(sys.argv[1], "user.late", b"x")' "$TS" 2>/dev/null; then
            hidden+=(attr-file attr-dir attr-nest/build attr-wt)
        fi ;;
    *) hidden=() ;;   # nothing there reports such a write
esac
for at in start move wait after walk last; do
    # What is in an item is read before the item itself, so the last point is too
    # late for a write to it.
    kinds=(copy append less mode nest/build wt-mode ${hidden[@]+"${hidden[@]}"})
    [[ "$at" == last ]] || kinds+=(child)
    mkdir -p "$root/late"
    rm -f "$root/late"/*
    rm -rf "$TS"/* "$TS"/.[!.]* "$RECORDS"/*.json
    git -C "$ENGINE" worktree prune
    echo old > "$TS/copy"
    echo new > "$root/copy-from"
    touch -r "$TS/copy" "$root/copy-from"
    touch -r "$root/copy-from" "$TS/copy"   # one precision for both
    echo old > "$TS/append"
    echo old > "$TS/idle-file"
    for f in less mode idle-dir nest/build child; do
        cmake_build "$TS/$f"
        echo x > "$TS/$f/extra"
        chmod 755 "$TS/$f"
        touch -r "$root/copy-from" "$TS/$f/extra"
    done
    git -C "$ENGINE" worktree add -q --detach "$TS/wt-mode"
    git -C "$ENGINE" worktree add -q --detach "$TS/wt-idle"
    chmod 755 "$TS/wt-mode"
    ln -s "$root/copy-from" "$TS/idle-link"
    for f in ${hidden[@]+"${hidden[@]}"}; do
        case "$f" in
            same | *-file) echo old > "$TS/$f" ;;
            *-link) ln -s "$root/copy-from" "$TS/$f" ;;
            *-wt) git -C "$ENGINE" worktree add -q --detach "$TS/$f" ;;
            *) cmake_build "$TS/$f" ;;
        esac
    done
    sleep 1
    began pool-6 "$(date +%s)"
    sleep 1
    echo now > "$TS/nest/keep"   # so that only the build in it is stale
    [[ ! -d "$TS/attr-nest" ]] || echo now > "$TS/attr-nest/keep"
    WRITE_AT="$at" LATE="$root/late" COPY_FROM="$root/copy-from" PATH="$root/bin:$PATH" clean --apply
    label="T8 a hidden write at the $at"
    assert_eq "$rc" 0 "$label: exit 0"
    assert_eq "$(cat "$TS/copy" 2>/dev/null)" "new" "$label: a time-preserving copy over a file survives"
    assert_contains "$(cat "$TS/append" 2>/dev/null)" "late" "$label: so does an append"
    [[ "$at" == last ]] \
        || assert_eq "$(cat "$TS/child/extra" 2>/dev/null)" "new" "$label: so does such a copy over a file inside a dir"
    for f in "${kinds[@]}"; do
        exists "$TS/$f" "$label: $f stays"
        assert_contains "$out" "$TS/$f (changed since discovery: written since discovery)" "$label: $f says why"
        [[ "$f" != attr-* || "$f" == attr-link ]] \
            || assert_eq "$(attribute "$TS/$f")" "late" "$label: $f still has its attribute"
    done
    assert_contains "$(git -C "$ENGINE" worktree list)" "tmp/wt-mode " "$label: the worktree is registered where it was"
    for f in idle-file idle-dir idle-link wt-idle; do gone "$TS/$f" "$label: $f, which nobody wrote to, goes"; done
    assert_eq "$(find "$TS" -name '.fleet-clean-aside*')" "" "$label: no aside dir is left"
done
rm -f "$root/bin"/*
ended pool-6
rm -rf "$TS"/* "$TS"/.[!.]*
git -C "$ENGINE" worktree prune
mkdir "$TS/a-vanishes" "$TS/b-stale"
echo "rm -rf '$TS/a-vanishes'" > "$root/vanish.sh"
FLEET_CLEAN_APPLY_HOOK="$root/vanish.sh" clean --apply
assert_eq "$rc" 0 "T8 an entry its owner deletes first is no failure"
gone "$TS/b-stale" "T8 and the pass goes on to the next"

summarize "fleet-clean temp-only write tests"
