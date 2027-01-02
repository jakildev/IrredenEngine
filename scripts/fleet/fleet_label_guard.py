#!/usr/bin/env python3
"""Refuse a dispatched session's direct writes to the owner's labels
(`human:hold` and `human:baseline-raise`) and to merge holds managed by
`fleet-merge-hold`.

Every fleet launch of `gh` asks `refusal` before anything runs: the shell shim
(`scripts/fleet/gh`), the accounting launcher and the Python launcher
(`fleet_github.launch`, `fleet_github.argv`), and the REST fallback
(`fleet_gh_fallback`), which turns one call into several writes and so asks
about the whole call first. A session is dispatched when `FLEET_DISPATCH_ID` is
set, whichever runtime it runs. The owner's own shell and the daemons are not.

What is refused: assigning such a label, removing it, renaming or deleting it in
the repository, and every write whose effect on one the call does not show. A
write that replaces an issue's whole label set is one of those, since nothing in
it says whether the label is there to lose. So are a GraphQL label mutation,
which names labels by opaque id, and a payload that cannot be read. Creating
the label in a repository's catalog assigns it to nothing and is allowed.

A merge hold's label is `fleet:merge-hold` or anything that starts with
`fleet:merge-hold-`, a name with no record included, because each of them blocks
the merge. No argument, variable or caller name lets one through here. The hold
tool checks its own rules and then writes through `fleet_github.write_hold_label`.

GitHub compares label names without case, so this does too.

CLI: `fleet_label_guard.py <gh argv...>` exits 0 when the call may run and 3
with the reason on stderr when it may not. It reads stdin only when the call
takes its payload from there (`wants_stdin`).
"""
import csv
import io
import json
import os
import re
import sys
from urllib.parse import parse_qsl, unquote

OWNER_LABELS = frozenset({"human:hold", "human:baseline-raise"})
_NAMED = " and ".join(sorted(OWNER_LABELS))
# The names of fleet_merge_class.MERGE_HOLD_LABEL and hold_name. They are spelled
# out here because every `gh` launch loads this module, and fleet_merge_class
# reaches outside this folder, which fleet-pr-closes-lint may not.
HOLD_LABEL = "fleet:merge-hold"
# The label of one hold, which names its record.
RECORD_LABEL = re.compile(rf"{HOLD_LABEL}-[0-9]+(?:\.[0-9a-f]{{12}})?")
DISPATCH_VAR = "FLEET_DISPATCH_ID"
EXIT_REFUSED = 3
USE_INSTEAD = (
    "To keep an approved pull request from merging until one named thing has happened, run "
    "`fleet-merge-hold set <PR> --reason <why>` with one of --after-merge <PR>, "
    "--after-close <issue>, --reading <what> or, for a baseline raise only the owner "
    "permits, --owner-step \"apply human:baseline-raise\".")
HOLD_TOOL = (
    "`fleet-merge-hold set <PR> --reason <why> <condition>` puts one on, `fleet-merge-hold "
    "release <PR>` takes off one whose condition is met, and --withdraw one this session set.")

COMMANDS = ("pr", "issue", "label", "api")
READ_VERBS = frozenset({"view", "list", "ls", "status", "diff", "checks"})
LABEL_FLAGS = frozenset({"--label", "-l", "--add-label", "--remove-label"})
# Flags that take a value. A long flag missing here is read as taking none, so
# the token after it is still looked at as a flag of its own.
ITEM_VALUE_FLAGS = frozenset({
    "--repo", "--label", "--add-label", "--remove-label", "--title", "--body", "--body-file",
    "--base", "--head", "--assignee", "--reviewer", "--milestone", "--project", "--template",
    "--recover", "--add-assignee", "--remove-assignee", "--add-reviewer", "--remove-reviewer",
    "--add-project", "--remove-project", "--name", "--description", "--color",
    *(f"-{c}" for c in "RlBHtTbFamprnc"),
})
API_VALUE_FLAGS = frozenset({
    "--method", "--header", "--raw-field", "--field", "--input", "--jq", "--template",
    "--hostname", "--cache", "--preview", *(f"-{c}" for c in "XHfFqtp"),
})
FIELD_FLAGS = frozenset({"-f", "--raw-field", "-F", "--field"})
TYPED_FIELD_FLAGS = frozenset({"-F", "--field"})
# A mutation that changes labels takes label ids (`labelIds`), or names a label
# or a labelable in its own field.
GRAPHQL_LABEL_WRITE = re.compile(r"Labelable\b|\blabelIds\b|\b(?:delete|update)Label\b")


class LabelRefused(PermissionError):
    """A call this module refuses, raised where the caller builds an argv. It
    is an OSError, which every launcher already handles as a failed launch."""


class _Unread(Exception):
    """The call does not show which labels it writes."""


class _Pairs(list):
    """A JSON object as its key and value pairs, repeated keys included."""


def dispatched(env=None):
    """Whether this process, or the environment it launches with, is a
    dispatched session's."""
    return any(str(source.get(DISPATCH_VAR) or "").strip()
               for source in (os.environ, env or {}))


def _is_owner_label(name):
    return str(name).strip().casefold() in OWNER_LABELS


def _is_hold_label(name):
    return f"{str(name).strip().casefold()}-".startswith(f"{HOLD_LABEL}-")


def _guarded(names):
    """Those of `names` that a dispatched session does not write."""
    return [name for name in names if _is_owner_label(name) or _is_hold_label(name)]


def parse_flags(args, value_flags):
    """`(positionals, [(flag, value)])`, following pflag: `--flag value`,
    `--flag=value`, `-f value`, `-fvalue`, `-f=value`, combined short flags,
    and `--` ending the flags."""
    positionals, flags, i = [], [], 0
    while i < len(args):
        token = args[i]
        i += 1
        if token == "--":
            positionals += args[i:]
            break
        if token.startswith("--"):
            name, eq, value = token.partition("=")
            if not eq:
                value = None
                if name in value_flags:
                    value = args[i] if i < len(args) else ""
                    i += 1
            flags.append((name, value))
        elif token.startswith("-") and token != "-":
            letters = token[1:]
            while letters:
                name, letters = f"-{letters[0]}", letters[1:]
                value = None
                if name in value_flags:
                    if letters:
                        value, letters = letters.removeprefix("="), ""
                    else:
                        value = args[i] if i < len(args) else ""
                        i += 1
                flags.append((name, value))
        else:
            positionals.append(token)
    return positionals, flags


def _split_command(args):
    """`(command, rest)`. gh accepts a flag ahead of its subcommand."""
    if args and not args[0].startswith("-"):
        return args[0], args[1:]
    for i, token in enumerate(args):
        if token in COMMANDS:
            return token, args[:i] + args[i + 1:]
    return "", args


def _label_values(value):
    """The names in a label flag's value, which gh reads as CSV."""
    try:
        return [name for row in csv.reader(io.StringIO(value or ""), strict=True) for name in row]
    except csv.Error as exc:
        raise _Unread(f"its label list is not readable: {exc}") from None


def _item_names(rest):
    """The guarded labels a `gh pr|issue` call assigns or removes."""
    positionals, flags = parse_flags(rest, ITEM_VALUE_FLAGS)
    if positionals and positionals[0] in READ_VERBS:
        return []
    return _guarded(name for flag, value in flags if flag in LABEL_FLAGS
                    for name in _label_values(value))


def _catalog_names(rest):
    """The guarded labels a `gh label` call renames or deletes."""
    positionals, flags = parse_flags(rest, ITEM_VALUE_FLAGS)
    if not positionals or positionals[0] not in ("edit", "delete"):
        return []
    return _guarded(positionals[1:]
                    + [value for flag, value in flags if flag in ("--name", "-n")])


def _read_source(name, stdin):
    """The bytes of a payload source: a file, or `-` for stdin."""
    if name == "-":
        if stdin is None:
            raise _Unread("its payload comes from a stdin this check cannot see")
        return stdin.encode() if isinstance(stdin, str) else stdin
    try:
        with open(name, "rb") as handle:
            return handle.read()
    except OSError as exc:
        raise _Unread(f"its payload {name} cannot be read: {exc.strerror}") from None


def _payload(flags, query, stdin):
    """`(pairs, document)`: every field the call sends, by name, and the parsed
    `--input` document or None."""
    pairs, document = list(query), None
    for flag, value in flags:
        if flag in FIELD_FLAGS:
            name, _, text = (value or "").partition("=")
            if flag in TYPED_FIELD_FLAGS and text.startswith("@"):
                text = _read_source(text[1:], stdin).decode("utf-8", "replace")
            pairs.append((name, text))
        elif flag == "--input":
            try:
                document = json.loads(_read_source(value, stdin).decode("utf-8-sig"),
                                      object_pairs_hook=_Pairs)
            except ValueError:
                raise _Unread("its payload is not JSON") from None
    return pairs, document


def _leaves(value):
    """Every string in a parsed document, object keys included."""
    if isinstance(value, _Pairs):
        for key, item in value:
            yield key
            yield from _leaves(item)
    elif isinstance(value, list):
        for item in value:
            yield from _leaves(item)
    elif isinstance(value, str):
        yield value


def _values_of(key, pairs, document):
    """`(present, strings)` for one payload key: `labels`, `labels[]` or
    `labels[][name]` as a field, or the key of an `--input` object."""
    found = [text for name, text in pairs if name.partition("[")[0] == key]
    inside = [value for name, value in document if name == key] \
        if isinstance(document, _Pairs) else []
    return bool(found or inside), found + [s for value in inside for s in _leaves(value)]


def endpoint_route(endpoint):
    """`(path segments, query pairs)` of an endpoint, decoded. gh takes a path
    or a full URL, and `api/v3` is the REST root of an Enterprise host."""
    path, _, query = endpoint.partition("#")[0].partition("?")
    path = re.sub(r"^https?://[^/]+", "", path, flags=re.IGNORECASE)
    parts = []
    for part in path.split("/"):
        while (decoded := unquote(part)) != part:
            part = decoded
        if part == "..":
            del parts[-1:]
        elif part not in ("", "."):
            parts.append(part)
    if parts[:2] == ["api", "v3"]:
        parts = parts[2:]
    return parts, parse_qsl(query, keep_blank_values=True)


def is_graphql(parts):
    return "/".join(parts).lower() in ("graphql", "api/graphql")


def _in_repository(parts):
    """The segments of a REST path after its repository; none outside one."""
    skip = {"repos": 3, "repositories": 2}.get(parts[0].lower() if parts else "", len(parts))
    return parts[skip:]


def _api_writes(rest, stdin):
    """The guarded labels a `gh api` call writes; `_Unread` when it writes
    labels it does not show."""
    positionals, flags = parse_flags(rest, API_VALUE_FLAGS)
    route, query = endpoint_route(positionals[0] if positionals else "")
    if is_graphql(route):
        pairs, document = _payload(flags, query, stdin)
        text = "\n".join([*(part for pair in pairs for part in pair), *_leaves(document)])
        if re.search(r"\bmutation\b", text) and GRAPHQL_LABEL_WRITE.search(text):
            raise _Unread("a GraphQL label mutation names labels by id")
        return []
    method = "POST" if any(f in FIELD_FLAGS or f == "--input" for f, _ in flags) else "GET"
    for flag, value in flags:
        if flag in ("-X", "--method"):
            method = (value or "").upper()
    for flag, value in flags:
        name, _, text = (value or "").partition(":")
        if flag in ("-H", "--header") and name.strip().lower() == "x-http-method-override":
            method = text.strip().upper()
    path = _in_repository(route)
    if method in ("GET", "HEAD") or not path:
        return []
    kind = path[0].lower()
    if kind == "labels" and len(path) > 1:
        names = ["/".join(path[1:])]
        if method != "DELETE":
            pairs, document = _payload(flags, query, stdin)
            for key in ("new_name", "name"):
                names += _values_of(key, pairs, document)[1]
        return _guarded(names)
    if kind != "issues":
        return []
    if len(path) == 1:
        return _guarded(_values_of("labels", *_payload(flags, query, stdin))[1])
    if len(path) == 2:
        if _values_of("labels", *_payload(flags, query, stdin))[0]:
            raise _Unread("it replaces the issue's whole label set")
        return []
    if path[2].lower() != "labels":
        return []
    if len(path) > 3:
        return _guarded(["/".join(path[3:])])
    if method != "POST":
        raise _Unread("it replaces or clears the issue's whole label set")
    pairs, document = _payload(flags, query, stdin)
    return _guarded([*(text for _, text in pairs), *_leaves(document)])


def wants_stdin(args):
    """Whether a `gh` call may take its payload from stdin."""
    return _split_command(list(args))[0] == "api" and any(
        token == "-" or token.endswith(("=-", "@-")) for token in args)


def refusal(args, stdin=None, env=None):
    """Why a dispatched session may not run `gh <args>`, or None. `stdin` is
    the payload the call will be given, where the caller holds it."""
    if not dispatched(env):
        return None
    command, rest = _split_command([str(arg) for arg in args])
    try:
        names = (_item_names(rest) if command in ("pr", "issue")
                 else _catalog_names(rest) if command == "label"
                 else _api_writes(rest, stdin) if command == "api" else [])
    except _Unread as exc:
        return (f"gh: refused: this write may change {_NAMED} or a merge "
                f"hold label: {exc}. Name each label, as in "
                "`gh issue edit <N> --add-label <label>`. "
                + USE_INSTEAD)
    if not names:
        return None
    if not any(map(_is_owner_label, names)):
        return (f"gh: refused: {names[0]} is a merge hold's label, and a dispatched session "
                "changes one only with the hold tool. " + HOLD_TOOL)
    return (f"gh: refused: {_NAMED} are the owner's labels, and a dispatched session neither "
            "sets nor removes them. " + USE_INSTEAD)


def require(args, stdin=None, env=None):
    """Raise LabelRefused when `refusal` has a reason."""
    reason = refusal(args, stdin, env)
    if reason:
        raise LabelRefused(reason)


def main(args):
    reason = refusal(args, sys.stdin.buffer.read() if wants_stdin(args) else None)
    if reason:
        print(reason, file=sys.stderr)
        return EXIT_REFUSED
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
