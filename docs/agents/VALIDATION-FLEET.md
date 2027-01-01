# VALIDATION-FLEET.md — fleet workflow validators

Validators for Fleet task execution, PR publication, checks, and label
transitions.

| Validator | Proves | Run | CI |
|---|---|---|---|
| Short PR checks | committed trial merge, including covered fast fleet tests. A committed raise alone can publish pending owner approval. Exit 1 for other new findings, 2 for incomplete evidence (ten-minute limit). Use a POSIX host with pinned tools. | `python3 scripts/short_checks.py --base origin/<base>` (optional `--pr N` verifies a baseline exception) | PR workflow steps indexed by `scripts/short_check_table.py`, drift tested in whitespace.yml |
| All-checks status | one `all-checks` commit status per PR head: `failure` if any other check failed, `pending` while one runs or an owed workflow has not reported, else `success`; missing always-run checks count only if already always-run on master at the earliest pull-request run, with unknown history failing closed. A stacked PR owes no long workflow; advisory, not required | `python3 scripts/fleet/fleet_checks_aggregate.py --repo <owner/name> --sha <head>` (posts the status; needs `gh` auth) | all-checks.yml on every workflow completion; fleet-tests.yml tests the helper |
| PR-body acceptance lint | each closing issue's criteria have evidence rows before publication | `fleet-pr-body-lint <issue> --body-file .pr-body.md [--repo game]` | fleet-tests.yml |
| PR closes lint | every issue the merge would close (title, every commit message raw, body code-stripped) is declared on a body link line | `fleet-pr-closes-lint --base <branch> --title <t> --body-file .pr-body.md [--repo game]`, or `--pr <N>`; 0 clean, 1 undeclared, 2 unreadable / zero commits | required pr-closes-lint.yml (`closes-lint`) on every push and title/body edit; red is a needs-fix per REVIEWER-PROTOCOL.md |
| Open-PR overlap | trial merges classify ancestry, inherited base conflicts, unsequenced overlap, stale stack bases, issue-blocked competitors and the stacks above them | `fleet-pr-overlap --base <branch> [--repo game]` — quote its rows and `VERDICT:` line; 0 clean, 1 overlap or sequenced, 3 block, 2 ungraded | fleet-tests.yml |
| Role/skill contract | every role or skill wrapper answers its shared flow's delta keys, with non-empty role and skill lanes | `fleet-validate-roles --strict --repo-root <engine-root>` | fleet-tests.yml |
| Label state machine | a label transition is a declared edge | `fleet-transition <edge> <N>` | fleet-tests.yml |
