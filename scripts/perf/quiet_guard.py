"""The guard flag the capture tools share, and the budget refusal they read."""

import argparse
from typing import List

QUIET_GUARD_FLAG = "--quiet-guard"
GUARD_ENV = "IR_QUIET_GUARD"
# `ir-acquire` prints this mark when the host's budget of closed dispatch is
# spent: the wait is up to a budget period, so a retry loop has nothing to wait for.
BUDGET_MARK = "QUIET-BUDGET"


def add_quiet_guard_argument(parser: argparse.ArgumentParser) -> None:
    parser.add_argument(
        QUIET_GUARD_FLAG,
        action="store_true",
        help="run every launch this tool makes inside a benchmark quiet window; a run that "
        "reads unguarded then fails",
    )


def quiet_guard_options(enabled: bool) -> List[str]:
    """What a driver adds to the command line of the tool it launches."""
    return [QUIET_GUARD_FLAG] if enabled else []
