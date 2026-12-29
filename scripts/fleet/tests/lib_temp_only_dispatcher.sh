# The real dispatcher on one stub pane, for the suites on lib_temp_only.sh that
# interrupt a session and launch into its pane again.
# Sourced, never executed, after lib_temp_only_sessions.sh. $root/sent gets what
# is typed into the pane; the pane has no name while $root/no-name exists. The
# clock is $root/now.

# A quiet window of the host would hold the launches.
export IR_LOCK_ROOT="$root/locks"
cat > "$root/bin/tmux" <<TMUX
#!/usr/bin/env bash
case "\$1" in
  list-panes) printf '%%1|pool|zsh\n' ;;
  display-message)
    if [[ "\$*" == *pane_current_path* ]]; then [[ -e "$root/no-name" ]] || echo /fake/.claude/worktrees/pool-1
    elif [[ "\$*" == *pane_pid* ]]; then echo 1; fi ;;
  send-keys) printf '%s\n' "\$*" >> "$root/sent" ;;
esac
exit 0
TMUX
for name in gh fleet-claim pgrep; do printf '#!/usr/bin/env bash\nexit 1\n' > "$root/bin/$name"; done
chmod +x "$root/bin"/*
echo '{"clones": [99999999999, 99999999999], "temp": [99999999999, 99999999999]}' > "$root/disk"
sidecar="$FLEET_SESSIONS_DIR/pool-1.session.json"
record="$RECORDS/pane-1.json"
# dispatch <epoch> [<ticks>]
dispatch() {
    rm -f "$record"
    echo "$1" > "$root/now"
    mkdir -p "$FLEET_STATE_DIR/triggers" "$FLEET_STATE_DIR/projections"
    : > "$FLEET_STATE_DIR/triggers/epic-steward"
    PATH="$root/bin:$PATH" FLEET_DISPATCH_MIN_GAP_SECONDS=0 FLEET_LOAD_CORES=14 FLEET_LOAD_AVG=0 \
        FLEET_LOAD_AWAKE="$1" FLEET_CONCURRENCY_EPIC_STEWARD=3 FLEET_RUNTIMES=claude \
        FLEET_RESERVATIONS_DIR="$root/reservations" BOOT_FANOUT_WINDOW_SECONDS=0 \
        "$DISPATCHER" --dispatch-role epic-steward "${2:-1}" >"$root/log" 2>&1
}
day=86400
