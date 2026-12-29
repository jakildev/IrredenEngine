"""Triage classes: trusted-author work an agent may approve or ask about.

triage-protocol.md § Graduation names the classes; this module is the one
judge of whether a staged entry or a `## Triage` comment meets its class's
bar. fleet-triage-sweep (apply and stamp) is the only writer and calls the
judge before any state label leaves it.
"""

import re

import fleet_model_field

AGENT_APPROVED = "fleet:agent-approved"
NO_PLAN = "fleet:no-plan"
APPROVE = "recommend-approve"
RECOMMEND = "fleet:triage-recommend"
NEEDS_HUMAN = "fleet:needs-human"
DIRECTION = "direction"
DEFAULT = "default"
MODELS = fleet_model_field.MODEL_CLASSES
FILERS = ("architect", "steward")
OWNER_ONLY = (
    "objective-amendment",
    "non-goal-crossing",
    "engine-api-removal",
    "gated-self-config",
    "fleet-mechanism",
    "product-call",
)

# class -> (required bar keys, the bar in one line)
CLASSES = {
    DEFAULT: ((), "ordinary trusted-author work"),
    "rebless": (
        ("measurement", "host", "confinement"),
        "a measured table on the named host and a confinement rule in the criteria"),
    "docs-capture": (
        ("ruling", "grep"),
        "the posted ruling it captures and a grep showing the doc lacks it on master"),
    "plan-residual": (
        ("plan", "decision"),
        "the approved ## Plan comment and the decision line that carves it out"),
    "verification-run": (
        ("criteria", "host", "no_plan"),
        "runnable criteria, a named host, and fleet:no-plan"),
    "objective-row": (
        ("objective", "row", "filer"),
        "the active objective file, the row verbatim, filed by the architect or the steward"),
}
GRADUATED = tuple(CLASSES)
# class -> labels its stamp writes beside the approval and model labels.
# Ingest queues a plan-less issue only on an opt-out label, so a class whose
# bar promises no plan must write that label itself.
CLASS_LABELS = {"verification-run": (NO_PLAN,)}


def check(class_name, bar):
    """(ok, reason) for stamping fleet:agent-approved on an entry of
    `class_name` citing `bar`, a mapping of bar key to citation."""
    if class_name == DIRECTION:
        return False, "direction-shaped work stays recommend-only"
    if class_name in OWNER_ONLY:
        return False, f"{class_name} requires the owner's answer"
    if class_name not in CLASSES:
        return False, (f"unknown class {class_name!r} "
                       f"(approval classes: {', '.join(GRADUATED)}; else {DIRECTION})")
    keys, statement = CLASSES[class_name]
    bar = bar if isinstance(bar, dict) else {}
    missing = [key for key in keys if not str(bar.get(key) or "").strip()]
    if missing:
        return False, (f"{class_name} bar incomplete: missing {', '.join(missing)} "
                       f"({statement})")
    if class_name == "objective-row" and str(bar["filer"]).strip().lower() not in FILERS:
        return False, (f"objective-row filer must be one of {', '.join(FILERS)}, "
                       f"got {bar['filer']!r}")
    if class_name == "verification-run" and _bare(bar["no_plan"]) != NO_PLAN:
        return False, (f"verification-run no_plan must be exactly {NO_PLAN}, "
                       f"got {bar['no_plan']!r}")
    return True, f"{class_name}: every bar line cited"


def labels_for(model, class_name):
    """The label set an approved stamp of `class_name` writes."""
    if model not in MODELS:
        raise ValueError(f"model must be one of {', '.join(MODELS)}, got {model!r}")
    if class_name not in CLASSES:
        raise ValueError(f"class must be one of {', '.join(GRADUATED)}, got {class_name!r}")
    return [AGENT_APPROVED, f"fleet:{model}", *CLASS_LABELS.get(class_name, ())]


_FIELD_RE = re.compile(r"^\*\*(?P<key>[A-Za-z ]+):\*\*\s*(?P<value>.*)$")
_BAR_LINE_RE = re.compile(r"^\s*[-*]\s*(?P<key>[a-z_]+)\s*:\s*(?P<value>.+)$")
_OPTION_LINE_RE = re.compile(r"^\s*[-*]\s*(?P<value>\S.*)$")
# One class name, decorated at most with backticks, brackets or asterisks.
# Prose beside the name refuses: fleet_model_field.declared_class would take
# the first token out of "sonnet — if the owner agrees", a stamp nobody made.
_MODEL_VALUE_RE = re.compile(rf"[`*\[\]\s]*({'|'.join(MODELS)})[`*\[\]\s]*", re.IGNORECASE)
_HEADING_RE = re.compile(r"^ {0,3}##[ \t]+Triage\b", re.IGNORECASE | re.MULTILINE)


def state_labels(names):
    """The fleet:/human: labels among `names`, sorted. Any one takes an issue
    out of the untriaged set, so a stamp writes nothing on it."""
    return sorted(name for name in names if name.startswith(("fleet:", "human:")))


def has_triage_heading(text):
    """Whether text carries a `## Triage` heading line. A prose mention of
    the heading mid-line is not one; any heading line is, so a skip on a
    quoted template errs toward writing nothing."""
    return bool(_HEADING_RE.search(text or ""))


def _bare(value):
    """`value` lowercased, stripped of backtick, bracket and asterisk decoration."""
    return str(value or "").strip("`*[] \t").lower()


def is_approve(verdict):
    """Whether a verdict value is exactly recommend-approve, decorated at most
    with backticks, brackets or asterisks. The verdict grammar is a closed
    set: a suffixed or extended value never grants approval."""
    return _bare(verdict) == APPROVE


def model_of(value):
    """The class a suggested-model value names, or None."""
    match = _MODEL_VALUE_RE.fullmatch(value or "")
    return match.group(1).lower() if match else None


def parse_triage_comment(text):
    """The fields of a `## Triage` comment: verdict, class, model, objective,
    basis (first line) and the bar mapping. A field the comment lacks is an
    absent key; `bar` is always present. The model field is read through
    fleet_model_field, the grammar every routing lane shares."""
    fields, bar, options, block = {}, {}, [], None
    for raw in text.splitlines():
        line = raw.rstrip()
        field = _FIELD_RE.match(line)
        if field:
            key = field.group("key").strip().lower()
            block = key if key in {"bar", "options"} else None
            if block is None:
                fields[key] = field.group("value").strip()
            continue
        if block == "bar":
            bar_line = _BAR_LINE_RE.match(line)
            if bar_line:
                bar[bar_line.group("key")] = bar_line.group("value").strip()
                continue
        elif block == "options":
            option_line = _OPTION_LINE_RE.match(line)
            if option_line:
                options.append(option_line.group("value").strip())
                continue
        if not line.strip():
            continue
        block = None
    fields["bar"] = bar
    fields["options"] = options
    model = fleet_model_field.model_field_value(text)
    if model is not None:
        fields["model"] = model
    return fields


def check_owner_question(fields):
    """(ok, reason) for an owner-only question that can be answered in one read."""
    question = str(fields.get("question") or "").strip()
    options = fields.get("options")
    recommendation = str(fields.get("recommendation") or "").strip()
    if (not question or "\n" in question or not question.endswith("?")
            or question.count("?") != 1
            or re.search(r"[.!?]\s+\S", question[:-1])):
        return False, "owner-only class needs one question sentence ending in ?"
    if not isinstance(options, list) or not 2 <= len(options) <= 4:
        return False, "owner-only class needs two to four options"
    if any(not str(option).strip() for option in options):
        return False, "owner-only class options must be non-empty"
    if not recommendation or "\n" in recommendation:
        return False, "owner-only class needs one recommendation"
    return True, "complete owner question"


def decide(fields):
    """(labels, reason) for a parsed comment.

    An empty label set is a hard refusal: the stamp path must post neither
    comment nor label when an owner-only question is malformed.
    """
    verdict = fields.get("verdict", "").strip()
    if not is_approve(verdict):
        return [RECOMMEND], f"verdict {verdict or '(none)'!r} is not exactly {APPROVE}"
    class_name = fields.get("class", DIRECTION).strip().lower()
    if class_name in OWNER_ONLY:
        ok, reason = check_owner_question(fields)
        return ([NEEDS_HUMAN], reason) if ok else ([], reason)
    ok, reason = check(class_name, fields.get("bar"))
    if not ok:
        return [RECOMMEND], reason
    model = model_of(fields.get("model"))
    if model is None:
        return [RECOMMEND], (f"suggested model {fields.get('model') or '(none)'!r} is not "
                             f"exactly one of {', '.join(MODELS)}")
    return labels_for(model, class_name), reason
