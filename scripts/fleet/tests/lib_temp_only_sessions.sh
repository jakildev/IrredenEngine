# How a dispatch ends or is interrupted, for the suites on lib_temp_only.sh.
# Sourced, never executed, after it.

id_of() { sed -n 's/.*"scratch_inventory":"\([^"]*\)".*/\1/p' "$1"; }

# retire [<epoch>] — what the dispatcher does once a dispatch has ended.
retire() { python3 "$HELPER" retire --now "${1:-$NOW}"; }
ended() { rm -f "$RECORDS/$1.json" "$FLEET_SESSIONS_DIR/$1.session.json"; retire; }

# interrupted <agent> — its record is gone and its session can be resumed; the
# record a resume publishes is $root/<agent>.json.
interrupted() {
    local id
    id=$(id_of "$RECORDS/$1.json")
    mv "$RECORDS/$1.json" "$root/$1.json"
    printf '{"session_id":"s","role":"worker","scratch_inventory":"%s","created_epoch":%s}\n' "$id" "$NOW" > "$FLEET_SESSIONS_DIR/$1.session.json"
}

# forget_dispatches — nothing runs, waits or is remembered.
forget_dispatches() {
    rm -rf "$RECORDS" "$FLEET_STATE_DIR/scratch-inventory" "$FLEET_SESSIONS_DIR"
    mkdir "$RECORDS" "$FLEET_SESSIONS_DIR"
}
