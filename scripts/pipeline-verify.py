#!/usr/bin/env python3
"""pipeline-verify — prove a creation's pipelines are registered unchanged.

The engine logs one line per pipeline event the first time that event's
pipeline executes (``SystemManager::logPipelineListing``)::

    PIPELINE RENDER: CameraControl#12 LightingToTrixel#20 TrixelToFramebuffer#21

``NAME`` is the system's registered name and ``id`` its ``SystemId``. Ids are
handed out in creation order, so a system's *create rank* — its ordinal among
every id in one run's listings — is its create order. The id value itself is
never compared: a creation that creates one extra unlisted system shifts every
later id without moving a rank.

``--record`` runs a target and stores its listing; a later run without it
compares against the stored listing, per event:

    IDENTICAL     names, order and create rank all equal
    CREATE-ORDER  names and order equal; every moved rank is printed
    FAIL          a stage was added, dropped or reordered, or an event's
                  pipeline appeared or vanished

Membership and order are behaviour (stages read each other through
``findSystem``), so FAIL is always a regression. CREATE-ORDER is safe only when
every ``kCreateEdges`` edge in ``pipeline_suite_registry.hpp`` still runs
forward; the caller states why.

Two configurations, both launched through this checkout's ``fleet-run``:
``capture`` (``--auto-screenshot 10``) and ``interactive``
(``--exit-after-frames 10``). The listing is backend-independent, so one host
proves it.

A stored listing belongs to one target, configuration and exact ``--demo-arg``
sequence. A listing stored under the bare configuration name is one recorded
without demo arguments; re-record it if it may come from a run that had some.

``--no-build`` refuses an executable that is not a current build of its
sources (``verify_common.require_fresh_builds``), as exit 2. So does a run whose
build directory is built again before its output is recorded or graded.

The same runs also count ``LIT-CANVAS`` warnings (``LIGHTING_TO_TRIXEL``
registered with no canvas carrying its components); the count is reported,
not graded.

Usage:
    python3 scripts/pipeline-verify.py --target IRAnalyticOracle --record
    python3 scripts/pipeline-verify.py --target IRAnalyticOracle
    python3 scripts/pipeline-verify.py --target IRLuaPerfGrid --config capture --no-build
    python3 scripts/pipeline-verify.py --compare recorded.txt current.log

Exit status: 0 every event IDENTICAL (or ``--record`` succeeded); 1 any FAIL;
3 no FAIL but some CREATE-ORDER; 2 usage error, a stale build, a failed run, or
no recorded listing.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from collections.abc import Callable
from dataclasses import dataclass, field
from pathlib import Path

import verify_common

PREFIX = "[pipeline-verify]"

CONFIGS: dict[str, list[str]] = {
    "capture": ["--auto-screenshot", "10"],
    "interactive": ["--exit-after-frames", "10"],
}

IDENTICAL = "IDENTICAL"
CREATE_ORDER = "CREATE-ORDER"
FAIL = "FAIL"
_SEVERITY = {IDENTICAL: 0, CREATE_ORDER: 1, FAIL: 2}

EXIT_FOR_VERDICT = {IDENTICAL: 0, FAIL: 1, CREATE_ORDER: 3}
EXIT_USAGE = 2

_ANSI_RE = re.compile(r"\x1b\[[0-9;]*m")
_LISTING_RE = re.compile(r"PIPELINE ([A-Z]+):((?: \S+#\d+)*)\s*$")
_ENTRY_RE = re.compile(r"(\S+)#(\d+)")
LIT_CANVAS_TOKEN = "LIT-CANVAS"

Listing = dict[str, list[tuple[str, int]]]


def parse_listing(text: str) -> Listing:
    """Every event's ``[(name, id), ...]`` from engine output or a stored listing.

    The first line per event wins; a later line for the same event is a
    second world's pipeline, not an edit of the first.
    """
    listing: Listing = {}
    for raw in text.splitlines():
        match = _LISTING_RE.search(_ANSI_RE.sub("", raw))
        if match is None or match.group(1) in listing:
            continue
        listing[match.group(1)] = [
            (name, int(sid)) for name, sid in _ENTRY_RE.findall(match.group(2))
        ]
    return listing


def format_listing(listing: Listing) -> str:
    """The stored form: one ``PIPELINE`` line per event, parseable by ``parse_listing``."""
    lines = []
    for event, entries in listing.items():
        body = "".join(f" {name}#{sid}" for name, sid in entries)
        lines.append(f"PIPELINE {event}:{body}")
    return "\n".join(lines) + "\n"


def create_ranks(listing: Listing) -> dict[int, int]:
    """``id -> rank``: each listed id's ordinal among all ids in the run."""
    ids = sorted({sid for entries in listing.values() for _, sid in entries})
    return {sid: rank for rank, sid in enumerate(ids)}


@dataclass
class EventResult:
    event: str
    verdict: str
    details: list[str] = field(default_factory=list)


def _membership_details(recorded: list[str], current: list[str]) -> list[str]:
    details = []
    dropped = [n for n in recorded if n not in current]
    added = [n for n in current if n not in recorded]
    if dropped:
        details.append("dropped: " + " ".join(dropped))
    if added:
        details.append("added: " + " ".join(added))
    for pos, (was, now) in enumerate(zip(recorded, current)):
        if was != now:
            details.append(f"first difference at position {pos}: recorded {was}, current {now}")
            break
    if len(recorded) != len(current):
        details.append(f"length {len(recorded)} -> {len(current)}")
    return details


def compare_listings(recorded: Listing, current: Listing) -> list[EventResult]:
    """One ``EventResult`` per event in either listing, recorded order first."""
    recorded_ranks = create_ranks(recorded)
    current_ranks = create_ranks(current)
    events = list(recorded) + [e for e in current if e not in recorded]
    results = []
    for event in events:
        if event not in current:
            results.append(EventResult(event, FAIL, ["pipeline absent from the current run"]))
            continue
        if event not in recorded:
            results.append(EventResult(event, FAIL, ["pipeline absent from the recorded run"]))
            continue
        was_names = [name for name, _ in recorded[event]]
        now_names = [name for name, _ in current[event]]
        if was_names != now_names:
            results.append(EventResult(event, FAIL, _membership_details(was_names, now_names)))
            continue
        moved = []
        for pos, ((name, was_id), (_, now_id)) in enumerate(zip(recorded[event],
                                                                current[event])):
            was_rank, now_rank = recorded_ranks[was_id], current_ranks[now_id]
            if was_rank != now_rank:
                moved.append(f"{event}[{pos}] {name}: create rank {was_rank} -> {now_rank}")
        results.append(EventResult(event, CREATE_ORDER if moved else IDENTICAL, moved))
    return results


def overall_verdict(results: list[EventResult]) -> str:
    worst = IDENTICAL
    for result in results:
        if _SEVERITY[result.verdict] > _SEVERITY[worst]:
            worst = result.verdict
    return worst


def lit_canvas_warning_count(text: str) -> int:
    return sum(1 for line in text.splitlines() if LIT_CANVAS_TOKEN in line)


def print_results(label: str, results: list[EventResult]) -> str:
    print(f"{PREFIX} {label}")
    for result in results:
        print(f"  {result.event:8} {result.verdict}")
        for detail in result.details:
            print(f"      {detail}")
    verdict = overall_verdict(results)
    print(f"{PREFIX} {label}: {verdict}")
    return verdict


def run_target(*, fleet_run: str, target: str, config: str, timeout: int,
               demo_args: list[str], worktree: Path, build_dir: Path,
               confirm_builds: Callable[[], None]) -> str:
    cmd = [fleet_run, "--build-dir", str(build_dir), "--timeout", str(timeout),
           target, *CONFIGS[config], *demo_args]
    rc, output = verify_common.run_capture(cmd, cwd=worktree)
    confirm_builds()
    if rc != 0:
        raise SystemExit(f"{PREFIX} {target} {config}: fleet-run exited {rc}")
    return output


def listing_path(listing_dir: Path, target: str, config: str,
                 demo_args: list[str]) -> Path:
    """Where the listing of one exact invocation is stored.

    The digest is of the JSON array, which keeps argument boundaries, order
    and repeats.
    """
    name = config
    if demo_args:
        name += "-" + hashlib.sha256(json.dumps(demo_args).encode()).hexdigest()[:16]
    return listing_dir / target / f"{name}.txt"


def _compare_files(recorded_file: Path, current_file: Path) -> int:
    recorded = parse_listing(recorded_file.read_text(errors="replace"))
    current = parse_listing(current_file.read_text(errors="replace"))
    if not recorded or not current:
        print(f"{PREFIX} no PIPELINE lines in "
              f"{recorded_file if not recorded else current_file}", file=sys.stderr)
        return EXIT_USAGE
    verdict = print_results(f"{recorded_file} vs {current_file}",
                            compare_listings(recorded, current))
    return EXIT_FOR_VERDICT[verdict]


def argument_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--target", help="CMake target, e.g. IRAnalyticOracle.")
    ap.add_argument("--record", action="store_true",
                    help="Store this run's listing as the reference instead of comparing.")
    ap.add_argument("--config", choices=(*CONFIGS, "both"), default="both",
                    help="Run configuration(s) (default: both).")
    ap.add_argument("--listing-dir", default=None,
                    help="Where recorded listings live (default: <build-dir>/pipeline-listings).")
    ap.add_argument("--build-dir", default=None,
                    help="CMake build dir (default: $IRREDEN_BUILD_DIR, else <repo>/build).")
    ap.add_argument("--no-build", action="store_true",
                    help="Skip `fleet-build`; refuse an executable that is not a "
                         "current build.")
    ap.add_argument("--timeout", type=int, default=180,
                    help="Per-run fleet-run timeout in seconds (default: 180).")
    ap.add_argument("--demo-arg", action="append", default=[], metavar="ARG",
                    help="Extra argument appended to every run (repeatable). Each "
                         "argument sequence has its own recorded listing.")
    ap.add_argument("--compare", nargs=2, metavar=("RECORDED", "CURRENT"),
                    help="Compare two files holding PIPELINE lines; launches nothing.")
    return ap


def main(argv: list[str] | None = None) -> int:
    ap = argument_parser()
    args = ap.parse_args(argv)

    if args.compare:
        return _compare_files(Path(args.compare[0]), Path(args.compare[1]))
    if not args.target:
        ap.print_usage(sys.stderr)
        print(f"{PREFIX} --target is required unless --compare is given", file=sys.stderr)
        return EXIT_USAGE

    worktree = verify_common.detect_worktree_root(Path.cwd())
    build_dir = verify_common.resolve_build_dir(args.build_dir, worktree)
    listing_dir = Path(args.listing_dir) if args.listing_dir else build_dir / "pipeline-listings"
    try:
        fleet_run = verify_common.resolve_fleet_run()
    except FileNotFoundError as exc:
        print(f"{PREFIX} {exc}", file=sys.stderr)
        return EXIT_USAGE
    configs = list(CONFIGS) if args.config == "both" else [args.config]

    if not args.no_build:
        verify_common.build_targets([args.target], worktree, build_dir)
    try:
        return _run_configs(args, configs, fleet_run, listing_dir, worktree, build_dir)
    except verify_common.StaleBuildExit as stale:
        print(f"{PREFIX} {stale}", file=sys.stderr)
        return EXIT_USAGE


def _run_configs(args: argparse.Namespace, configs: list[str], fleet_run: str,
                 listing_dir: Path, worktree: Path, build_dir: Path) -> int:
    confirm_builds = verify_common.require_fresh_builds(build_dir, [args.target])
    verdicts = []
    for config in configs:
        stored = listing_path(listing_dir, args.target, config, args.demo_arg)
        if not args.record and not stored.is_file():
            print(f"{PREFIX} no recorded listing at {stored}; run with --record first",
                  file=sys.stderr)
            return EXIT_USAGE
        output = run_target(fleet_run=fleet_run, target=args.target, config=config,
                            timeout=args.timeout, demo_args=args.demo_arg, worktree=worktree,
                            build_dir=build_dir, confirm_builds=confirm_builds)
        current = parse_listing(output)
        warnings = lit_canvas_warning_count(output)
        if not current:
            print(f"{PREFIX} {args.target} {config}: no PIPELINE lines in the run output "
                  "(a release build logs nothing)", file=sys.stderr)
            return EXIT_USAGE
        label = f"{args.target} {config}"
        if args.record:
            stored.parent.mkdir(parents=True, exist_ok=True)
            stored.write_text(format_listing(current))
            print(f"{PREFIX} {label}: recorded {', '.join(current)} -> {stored}")
            print(f"{PREFIX} {label}: lit-canvas warnings: {warnings}")
            continue
        recorded = parse_listing(stored.read_text())
        verdicts.append(print_results(label, compare_listings(recorded, current)))
        print(f"{PREFIX} {label}: lit-canvas warnings: {warnings}")

    if args.record:
        return 0
    worst = overall_verdict([EventResult("", v) for v in verdicts])
    print(f"{PREFIX} VERDICT: {worst}")
    return EXIT_FOR_VERDICT[worst]


if __name__ == "__main__":
    sys.exit(main())
