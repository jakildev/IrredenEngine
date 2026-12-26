---
name: decision-round
description: >-
  Runs one timed owner-decision round from the engine architect pane:
  checks whether enough owner decisions wait, clears the four granted
  no-judgment rows, briefs, notifies, asks in batches of at most four,
  applies the answers and records them. Use when the recurring round check
  prints open, or when the owner says "run a decision round"; never from
  another pane.
---

# decision-round (Irreden Engine)

**The flow lives in [`docs/agents/skills/decision-round.md`](../../../docs/agents/skills/decision-round.md).**
Read it first, then apply the deltas below.

## Deltas (Irreden Engine)

| Delta key | Engine value |
|---|---|
| **round check** | `fleet-decisions --round-check` |
| **notifier** | `fleet-notify` |
| **pane** | `opus-architect` |
