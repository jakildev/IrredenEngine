"""Structured-field validation for epic-decomposition stacks.

The architect files a multi-issue epic ("stack") via the ``file-epic`` skill:
an umbrella issue plus one child per phase, each child chaining
``**Blocked by:** #<prior>``. The scout's ``blocked_by`` parser and
``fleet-claim``'s ``find-stackable-blockers`` predicate only read the
**standalone** structured lines the template prescribes (SKILL.md step 5):

    **Model:** <fable|opus|sonnet>
    **Part of epic:** #<umbrella>
    **Blocked by:** #<prior>            # non-root children only

Prose forms — a header bullet like ``**Epic:** #N · **Blocked on T1 + docs
PR #M**`` — are read by check_blockers / the scout only as a ``Blocked on``
fallback; the canonical standalone ``**Blocked by:** #N`` line is what the
queue relies on, so a prose-only child still warrants a warning. Multiple
blockers — whether ``#A, #B`` on one line or several ``**Blocked by:**``
lines — are supported: the gate unions every ref and find-stackable-blockers
live-resolves them. This module is the pure predicate half of
``fleet-validate-stack``; the executable supplies the ``gh`` I/O.

The shared model-field reader also accepts decorated, list-item, suggested,
and inline-metadata forms used by the live queue.  A second class token is
qualifier prose and produces a warning while the first token controls routing.

Severity split — a finding is an ``error`` only when it is an unambiguous
template violation (no false-positive possible); it is a ``warn`` when the
body is genuinely ambiguous. The one ambiguous case is a *missing* ``**Blocked
by:**`` line on a non-lowest-numbered child: that is either drift (forgot the
line) or a legitimate interior root of a multi-root epic (a sibling
root plus later follow-ons), and the body alone cannot distinguish them.
``--strict`` in the CLI promotes that warning to an error for known linear
chains.

Membership is decided by ``fleet_epic_membership``: discovery accepts every
recognized spelling, validation requires the canonical line and quotes the
variant it found instead. A closed child's findings are reported at ``warn``
— nothing reads a closed issue's fields — so an all-closed legacy stack
passes unless ``--strict`` is given.
"""
import json
import re
import sys

import fleet_blocked_by
import fleet_github
import fleet_trust
from fleet_epic_membership import (
    canonical_epic_refs,
    epic_refs,
    membership_lines,
)
from fleet_model_field import class_tokens

# Optional per-task effort override; when the line is present its value
# must be one the dispatcher understands (scout drops invalid values).
_EFFORT_LINE_RE = re.compile(r"^\*\*Effort:\*\*\s*(\S+)", re.MULTILINE)
_EFFORT_LEVELS = {"low", "medium", "high", "xhigh", "max"}
_BLOCKED_BY_LINE_RE = re.compile(r"^\*\*Blocked by:\*\*.*$", re.MULTILINE)
_HASH_REF_RE = re.compile(r"#(\d+)\b")
# Multiple blockers are supported (see validate_child): a line may
# carry one or more ``#N`` refs, and a child may carry more than one
# ``**Blocked by:**`` line. The only malformed shape is a line that names no
# ``#N`` at all.

ERROR = "error"
WARN = "warn"


def _norm(body):
    """Collapse CRLF/CR so ``^``/``$`` anchors land on real line breaks."""
    return (body or "").replace("\r\n", "\n").replace("\r", "\n")


def is_epic_child(body, umbrella):
    """True iff ``body`` declares membership in ``#umbrella``.

    Uses the tolerant discovery grammar (``fleet_epic_membership.epic_refs``),
    so a variant-spelled child is found here and then flagged by
    ``validate_child`` rather than silently skipped.
    """
    try:
        n = int(umbrella)
    except (TypeError, ValueError):
        return False
    return n in epic_refs(body)


def is_closed(state):
    """True for a ``gh`` issue state of ``CLOSED`` in either case."""
    return (state or "").upper() == "CLOSED"


def validate_child(body, umbrella, is_head, state="OPEN"):
    """Return a list of ``{"severity", "msg"}`` findings (empty == clean).

    ``is_head`` exempts the chain head (lowest-numbered child — see
    ``validate_stack``) from the ``**Blocked by:**`` expectation. A *missing*
    line on a non-head child is a ``warn`` (could be a legitimate interior
    root), not an ``error``, because the body alone cannot tell drift from a
    real root. Malformed / multi-ref lines and a wrong epic field are
    ``error`` — those are unambiguous.

    A closed child's findings are all ``warn``: no queue consumer reads a
    closed issue's fields, so they cannot fail a stack, only inform it.
    """
    try:
        n = int(umbrella)
    except (TypeError, ValueError):
        return [{"severity": ERROR, "msg": "invalid umbrella issue number: %r"
                 % (umbrella,)}]

    b = _norm(body)
    findings = []

    def err(msg):
        findings.append({"severity": ERROR, "msg": msg})

    def warn(msg):
        findings.append({"severity": WARN, "msg": msg})

    model_tokens = class_tokens(b)
    model = model_tokens[0] if model_tokens else None
    if model is None:
        err("missing or unrecognized `**Model:**` field (ingest will WARN and "
            "default to `fleet:opus`; the scout leaves it untagged)")
    elif len(model_tokens) > 1:
        warn("`**Model:**` contains multiple class tokens; consumers read the "
             "leading token `%s`, and later class tokens are qualifier prose"
             % model)

    effort_m = _EFFORT_LINE_RE.search(b)
    if effort_m and effort_m.group(1).lower() not in _EFFORT_LEVELS:
        err("`**Effort:**` value %r is not one of low|medium|high|xhigh|max "
            "(the scout will ignore it and the class default will apply)"
            % effort_m.group(1))

    if n not in canonical_epic_refs(b):
        variant = next((line for line, refs in membership_lines(b)
                        if n in refs), None)
        if variant is not None:
            err("declares membership as `%s` instead of a standalone "
                "`**Part of epic:** #%d` line (the canonical form the "
                "file-epic template emits)" % (variant, n))
        else:
            err("missing standalone `**Part of epic:** #%d` line" % n)

    if not is_head:
        bb_lines = _BLOCKED_BY_LINE_RE.findall(b)
        if not bb_lines:
            if fleet_blocked_by.blocked_by_is_plain_only(b):
                warn("declares its blocker via the degraded plain "
                     "`Blocked by: #N` form only — use the canonical "
                     "standalone `**Blocked by:** #N` line (file-epic "
                     "discovery and the queue parsers key on the bold "
                     "form; the shared parser reads the plain form as a "
                     "#1749 backstop, but it stays a filing-time contract "
                     "violation, #1786)")
            else:
                warn("no standalone `**Blocked by:** #N` line — drift if "
                     "this child chains on a sibling (prose `Blocked on "
                     "...` headers are read only as a fallback; the "
                     "standalone line is canonical); fine if it is a "
                     "genuine independent root")
        else:
            # Multiple blockers are supported: check_blockers gates on
            # the union of every `#N` across all `**Blocked by:**` lines, and
            # find-stackable-blockers live-resolves them (stacking on the last
            # unresolved ref as the others merge). So neither multi-ref
            # (`#A, #B`) nor several lines is an error — only a line that names
            # no `#N` at all is malformed.
            for ln in bb_lines:
                val = re.sub(r"^\*\*Blocked by:\*\*\s*", "", ln,
                             flags=re.IGNORECASE).strip()
                if val.lower().startswith("(none"):
                    continue
                if not _HASH_REF_RE.search(val):
                    err("malformed `**Blocked by:**` line (expected one or "
                        "more `#N` refs, e.g. `**Blocked by:** #1308` or "
                        "`**Blocked by:** #1308, #1309`): %r" % ln)

    if is_closed(state):
        for f in findings:
            f["severity"] = WARN
    return findings


def validate_stack(children, umbrella):
    """Validate every child of a stack; return a structured result dict.

    ``children`` is a list of ``{"number": int, "body": str, "title"?: str,
    "state"?: str}``; a missing ``state`` reads as open.
    The lowest-numbered child is treated as the chain head (file-epic files
    sequentially, so creation order == ascending issue number). Result shape::

        {"ok": bool,            # no errors (warnings do not clear ok)
         "n_errors": int, "n_warnings": int, "empty": bool,
         "children": [{"number", "title", "state", "is_head",
                       "findings": [{"severity","msg"}],
                       "n_errors", "n_warnings", "ok"}, ...]}
    """
    if not children:
        return {"ok": True, "empty": True, "n_errors": 0, "n_warnings": 0,
                "children": []}

    ordered = sorted(children, key=lambda c: c["number"])
    head_num = ordered[0]["number"]
    results = []
    n_errors = n_warnings = 0
    for c in ordered:
        is_head = c["number"] == head_num
        state = "CLOSED" if is_closed(c.get("state")) else "OPEN"
        findings = validate_child(c.get("body", ""), umbrella, is_head, state)
        e = sum(1 for f in findings if f["severity"] == ERROR)
        w = sum(1 for f in findings if f["severity"] == WARN)
        n_errors += e
        n_warnings += w
        results.append({
            "number": c["number"],
            "title": c.get("title", ""),
            "state": state,
            "is_head": is_head,
            "findings": findings,
            "n_errors": e,
            "n_warnings": w,
            "ok": e == 0,
        })
    return {
        "ok": n_errors == 0,
        "empty": False,
        "n_errors": n_errors,
        "n_warnings": n_warnings,
        "children": results,
    }


def _run_gh_json(args):
    """Run a gh command expecting JSON on stdout; return parsed value or None."""
    proc = fleet_github.run(args, capture_output=True, text=True)
    if proc.returncode != 0:
        print("fleet_validate_stack: gh failed: %s" % (proc.stderr or "").strip(),
              file=sys.stderr)
        return None
    try:
        return json.loads(proc.stdout)
    except json.JSONDecodeError as e:
        print("fleet_validate_stack: could not parse gh output: %s" % e, file=sys.stderr)
        return None


# The coarse candidate net's page size; a result this long may be truncated.
DISCOVERY_LIMIT = 200


def discover_children(slug, umbrella, state="all"):
    """Find children of ``umbrella`` via coarse search + precise membership filter.

    Coarse search via ``gh issue list`` with ``--search "in:body #<N>"`` to get
    candidate issues, then filters to genuine children via ``is_epic_child``.

    This is the single-source child-discovery implementation; both
    ``fleet-validate-stack`` and ``fleet-epic-status`` import this function so
    discovery logic cannot diverge between tools.

    ``state`` is passed directly to ``gh issue list --state``; the default
    ``"all"`` includes closed children, which a close-out audit needs.
    Returns a list of dicts with ``number``, ``title``, ``body``, ``state``,
    ``labels`` keys as returned by ``gh issue list --json``. The umbrella
    itself is never its own child, and neither is an issue GitHub marks as
    opened by an outside account: anyone can write the membership line. A
    child whose author cannot be read keeps its place with its title and body
    withheld, because a missing child reads as delivered.
    """
    n = int(umbrella)
    candidates = _run_gh_json([
        "issue", "list", "--repo", slug,
        "--search", "in:body #%d" % n, "--state", state,
        "--limit", str(DISCOVERY_LIMIT),
        "--json", "number,title,body,state,labels,author",
    ])
    if candidates is None:
        return []
    if len(candidates) >= DISCOVERY_LIMIT:
        print("fleet_validate_stack: candidate search for #%d filled --limit "
              "%d; the child list may be truncated" % (n, DISCOVERY_LIMIT),
              file=sys.stderr)
    children = [c for c in candidates
                if c.get("number") != n and is_epic_child(c.get("body", ""), n)]
    unvouched = fleet_trust.unvouched_rows(children, slug, fleet_github.rest_reader(slug))
    unread = [c for c in children if unvouched.get(c["number"], True) is None]
    for child in unread:
        fleet_trust.withhold_issue(child)
    if unread:
        print("fleet_validate_stack: withheld, author could not be read: %s"
              % " ".join("#%d" % c["number"] for c in unread), file=sys.stderr)
    return [c for c in children if unvouched.get(c["number"]) is not False]


# ---------------------------------------------------------------------------
# Checklist helpers (--check-checklist)
# ---------------------------------------------------------------------------

_CHECKLIST_ITEM_RE = re.compile(r"^\s*-\s*\[([ xX])\]\s*#(\d+)", re.MULTILINE)


def parse_checklist(body):
    """Return ``{number: checked}`` from an umbrella body checklist.

    Matches ``- [ ] #N`` and ``- [x] #N`` (case-insensitive) anywhere in the
    body so it works regardless of which Markdown section the checklist lives
    under (``## Children``, the top-level list, etc.).
    """
    result = {}
    for m in _CHECKLIST_ITEM_RE.finditer(_norm(body or "")):
        checked = m.group(1).lower() == "x"
        number = int(m.group(2))
        result[number] = checked
    return result


def check_checklist(umbrella_body, child_numbers):
    """Compare umbrella body checklist against discovered child issue numbers.

    ``child_numbers`` is an iterable of ints from the stack discovery pass
    (children whose bodies declare membership in ``#<umbrella>``).

    Returns a list of drift dicts::

        [{"kind": str, "number": int}, ...]

    Kinds:

    ``missing-from-checklist``
        A discovered child is not mentioned in the umbrella checklist at all.
        The steward / file-epic should add it.

    ``in-checklist-not-discovered``
        The checklist references an issue number that no discovered child body
        claims (its membership line is absent or the issue was
        deleted / renumbered), or discovery ran under a narrower ``--state``
        than ``all``.  Informational.
    """
    checklist = parse_checklist(umbrella_body)
    child_set = set(child_numbers)

    drift = []
    for n in sorted(child_set - set(checklist.keys())):
        drift.append({"kind": "missing-from-checklist", "number": n})
    for n in sorted(set(checklist.keys()) - child_set):
        drift.append({"kind": "in-checklist-not-discovered", "number": n})
    return drift
