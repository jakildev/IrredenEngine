# VALIDATION-FLEET.md — fleet workflow validators

Validators for Fleet task execution, PR publication, checks, and label
transitions.

| Validator | Proves | Run | CI |
|---|---|---|---|
| All-checks status | one `all-checks` commit status per PR head: `failure` if any other check failed, `pending` while one runs or an owed workflow has not reported, else `success`; missing always-run checks count only if already always-run on master at the earliest pull-request run, with unknown history failing closed. A stacked PR owes no long workflow; advisory, not required | `python3 scripts/fleet/fleet_checks_aggregate.py --repo <owner/name> --sha <head>` (posts the status; needs `gh` auth) | all-checks.yml on every workflow completion; fleet-tests.yml tests the helper |
| PR-body acceptance lint | each closing issue's criteria have evidence rows before publication | `fleet-pr-body-lint <issue> --body-file .pr-body.md [--repo game]` | fleet-tests.yml |
| PR closes lint | every issue the merge would close (title, every commit message raw, body code-stripped) is declared on a body link line | `fleet-pr-closes-lint --base <branch> --title <t> --body-file .pr-body.md [--repo game]`, or `--pr <N>`; 0 clean, 1 undeclared, 2 unreadable / zero commits | required pr-closes-lint.yml (`closes-lint`) on every push and title/body edit; red is a needs-fix per REVIEWER-PROTOCOL.md |
| Open-PR overlap | trial merges classify ancestry, inherited base conflicts, unsequenced overlap, stale stack bases, issue-blocked competitors and the stacks above them | `fleet-pr-overlap --base <branch> [--repo game]` — quote its rows and `VERDICT:` line; 0 clean, 1 overlap or sequenced, 3 block, 2 ungraded | fleet-tests.yml |
| Role/skill contract | every role or skill wrapper answers its shared flow's delta keys, with non-empty role and skill lanes | `fleet-validate-roles --strict --repo-root <engine-root>` | fleet-tests.yml |
| Label state machine | a label transition is a declared edge | `fleet-transition <edge> <N>` | fleet-tests.yml |
| Lua API check | tracked creation Lua reads no global and no engine API field that the generated definitions, the creation or a shrink-only baseline of creation-bound names lack; each check root proves its run with a canary file, so an aborted check exits 2 | `python3 scripts/lua_api_check.py [--root <dir>]` with the pinned LuaLS on `PATH` (`--fetch <dir>` unpacks it); 0 clean, 1 findings, 2 no verdict. Suite: `python3 scripts/tests/test_lua_api_check.py` | lua-api-check.yml, with a planted-mistake control |
