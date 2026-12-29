#!/usr/bin/env bash
# fleet-clean --temp-only: a dispatch that resumes during a pass keeps its scratch.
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
source "$(dirname "$0")/lib_temp_only_sessions.sh"

echo "T14: a dispatch resumes during the pass"
# Every place of a pass at which the resume can publish its record: before it, as
# it asks who owns what and once it has the answer, before an item, as the helper
# starts on one and once it returned, at the last look's last check, and as the
# deletion starts. The first item to get there would be the session's own, if the
# pass took any of those for one. "unnamed": nothing names the inventory yet.
cat > "$root/resume.sh" <<RESUME
resume() {
    [[ "\$RESUME_AT" != "\$1" || -e "$RECORDS/pool-2.json" ]] || cp "$root/pool-2.json" "$RECORDS/pool-2.json"
}
RESUME
cat > "$root/bin/python3" <<PY
#!/usr/bin/env bash
source "$root/resume.sh"
[[ "\${2:-}" != @(protected|aside) ]] || resume "\$2-start"
"$real_python" "\$@"
status=\$?
[[ "\${2:-}" != @(protected|aside) ]] || resume "\$2-end"
exit "\$status"
PY
cat > "$root/bin/find" <<FIND
#!/usr/bin/env bash
source "$root/resume.sh"
[[ "\$*" != *fleet-clean-aside*" -maxdepth 0 "* ]] || resume last-check
exec "$(command -v find)" "\$@"
FIND
for name in git mv; do
    cat > "$root/bin/$name" <<CMD
#!/usr/bin/env bash
source "$root/resume.sh"
[[ "\$*" != *"worktree remove"* && "\$*" != *.judged ]] || resume deletion
exec "$(command -v "$name")" "\$@"
CMD
done
chmod +x "$root/bin"/*
echo "source '$root/resume.sh'; resume item" > "$root/hook.sh"
for named in sidecar unnamed; do
    for at in before protected-start protected-end item aside-start aside-end last-check deletion; do
        label="T14 $named, resumed at: $at"
        rm -rf "$TS"/* "$TS"/.[!.]*
        git -C "$ENGINE" worktree prune
        forget_dispatches
        mkdir "$TS/shared" "$TS/z-peer"
        git -C "$ENGINE" worktree add -q --detach "$TS/z-wt"
        sleep 1
        began pool-2 "$(date +%s)"
        sleep 1
        mkdir "$TS/a-scratch"
        echo mine > "$TS/a-scratch/f"
        git -C "$ENGINE" worktree add -q --detach "$TS/a-wt"
        cmake_build "$TS/shared/build"
        interrupted pool-2
        [[ "$named" == sidecar ]] || rm -f "$FLEET_SESSIONS_DIR/pool-2.session.json"
        [[ "$at" != before ]] || cp "$root/pool-2.json" "$RECORDS/pool-2.json"
        RESUME_AT="$at" FLEET_CLEAN_APPLY_HOOK="$root/hook.sh" PATH="$root/bin:$PATH" clean --apply
        exists "$RECORDS/pool-2.json" "$label: it was"
        assert_eq "$rc" 0 "$label: exit 0"
        assert_eq "$(cat "$TS/a-scratch/f" 2>/dev/null)" "mine" "$label: its scratch stays"
        exists "$TS/a-wt/.gitignore" "$label: so does its worktree"
        exists "$TS/shared/build/CMakeCache.txt" "$label: and its build in an older dir"
        gone "$TS/z-peer" "$label: an older entry goes"
        gone "$TS/z-wt" "$label: so does an older worktree"
    done
done
rm -f "$root/bin"/* "$root/hook.sh"

summarize "fleet-clean temp-only resume tests"
