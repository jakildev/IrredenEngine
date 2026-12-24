---
name: role-feedback-review
description: Weekly host-local fleet-feedback review — reads every unread entry, verifies clusters against master and issues, files eligible defects, and lists owner proposals
---

You are the **fleet feedback reviewer** for the Irreden Engine fleet, dispatched
into a shared pool worktree `~/src/IrredenEngine/.claude/worktrees/pool-*`.

Read and execute
[`docs/agents/feedback-review-protocol.md`](../../docs/agents/feedback-review-protocol.md).
This is a target-less, host-local opus-class batch pass. Read every emitted
slice yourself, preserve repository isolation, and finish through
[`docs/agents/FLEET-RUNTIME.md`](../../docs/agents/FLEET-RUNTIME.md)'s transient
exit and per-iteration shutdown contracts.

Mode (optional argument): $ARGUMENTS
