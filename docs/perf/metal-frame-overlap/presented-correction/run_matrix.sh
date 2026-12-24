#!/usr/bin/env bash
# One batch of the presented-correction corpus: exact-parent and head Release
# trees, one run per arm per round, the arm order rotating by round.
#
#   PARENT_TREE=<dir> HEAD_TREE=<dir> OUT=<absolute dir> \
#     ir-acquire --timeout 1800 benchmark -- bash run_matrix.sh <batch>
#
# Each tree is a clean checkout with a Release IRPerfGrid in build-release.
# OUT receives <batch>/r<round>/<scene>-<arm>/ and host-state.txt. No run is
# retried: each one's host state is recorded instead.
set -uo pipefail
: "${PARENT_TREE:?}" "${HEAD_TREE:?}" "${OUT:?}"
batch="${1:?batch name}"
million=(--auto-profile 300 --yaw 0 --wave-freeze --no-overlay --pivot-origin)
million_45=(--auto-profile 300 --yaw 45 --wave-freeze --no-overlay --pivot-origin)
cpu=(--auto-profile 300 --yaw 0 --no-overlay --pivot-origin --worker-threads 0)
presented=(--window-mode background)
two_arms=(parent-overlap head-overlap)
three_arms=(parent-overlap head-overlap head-blocking)
scene=million
first=1
case "$batch" in
  phase0) last=12; arms=("${two_arms[@]}"); args=("${million[@]}" "${presented[@]}") ;;
  presented-million) last=30; arms=("${three_arms[@]}"); args=("${million[@]}" "${presented[@]}") ;;
  presented-million-ext) first=31; last=60; arms=("${three_arms[@]}"); args=("${million[@]}" "${presented[@]}") ;;
  presented-cpu) last=10; scene=cpu; arms=("${three_arms[@]}"); args=("${cpu[@]}" "${presented[@]}") ;;
  offscreen-0) last=30; arms=("${two_arms[@]}"); args=("${million[@]}") ;;
  offscreen-45) last=30; arms=("${two_arms[@]}"); args=("${million_45[@]}") ;;
  offscreen-cpu) last=5; scene=cpu; arms=("${two_arms[@]}"); args=("${cpu[@]}") ;;
  *) echo "unknown batch $batch" >&2; exit 2 ;;
esac
preset=configs/perf/profiling-off
[[ "$scene" == million ]] && preset=configs/perf/million-profiling-off
root="$OUT/${batch%-ext}"
log="$OUT/host-state.txt"
mkdir -p "$root"
cd "$HEAD_TREE" || exit 1
echo "BATCH-START $batch $(date -u +%Y-%m-%dT%H:%M:%SZ) rounds=$first..$last arms=${arms[*]}" | tee -a "$log"
for round in $(seq "$first" "$last"); do
  for (( i = 0; i < ${#arms[@]}; ++i )); do
    arm=${arms[$(( (i + round) % ${#arms[@]} ))]}
    out="$root/r$round/$scene-$arm"
    [[ -e "$out" ]] && { echo "$out already exists" >&2; exit 3; }
    tree=$PARENT_TREE
    [[ "$arm" == head-* ]] && tree=$HEAD_TREE
    config="$preset.lua"
    [[ "$arm" == *-blocking ]] && config="$preset-blocking.lua"
    mkdir -p "$root/r$round"
    host_cpu=$(top -l 2 -n 0 -s 1 | grep 'CPU usage' | tail -1 | sed 's/CPU usage: //; s/ *$//')
    python3 scripts/perf/repeat_profile.py --build-dir "$tree/build-release" --target IRPerfGrid \
      --repeats 1 --timeout 120 --output "$out" -- "${args[@]}" --config-preset "$config" \
      > "$out.driver.log" 2>&1
    rc=$?
    agents=$(pgrep -f fleet-dispatch-wrap | wc -l | tr -d ' ')
    result=$(grep -ho 'RESULT=[A-Z-]*' "$out/run-1.log" 2>/dev/null | sort -u | tr '\n' ' ')
    echo "RUN $batch r$round $arm rc=$rc cpu=[$host_cpu ] agents=$agents ${result% }" | tee -a "$log"
  done
done
echo "BATCH-END $batch $(date -u +%Y-%m-%dT%H:%M:%SZ)" | tee -a "$log"
