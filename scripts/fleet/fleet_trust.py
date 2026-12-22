"""Whose text the fleet reads.

On a public repository any account can open an issue, comment and review.
A label takes write access, so a label is the owner's word; the text under
it is not. The fleet acts on an issue or pull request, and reads a comment
or review, only when GitHub says a trusted account wrote it:

- the repository's owner, a member or a collaborator, by the association
  GitHub computes for every author; or
- a bot. A bot account writes to a repository only through an App its owner
  installed there or through one of the repository's own workflows.

Two spellings reach the fleet. A REST row carries `user.type` and
`author_association`. A `gh --json` row carries `authorAssociation` and a
login with no account type, so a bot reads there like any outside account
and is settled by its REST row, matched on the node id both spellings share.

A marker that moves fleet state takes more than a trusted author: only the
fleet's own accounts write one (`from_fleet`, `opened_by_fleet`).
"""

FLEET_OWNER = "jakildev"

TRUSTED_ASSOCIATIONS = frozenset({"OWNER", "MEMBER", "COLLABORATOR"})

WITHHELD = ("[withheld: written by an account outside this repository; "
            "the fleet does not read it]")


def association_trusted(value):
    return isinstance(value, str) and value.upper() in TRUSTED_ASSOCIATIONS


def rest_trusted(row):
    """Whether a trusted account wrote a REST issue, comment or review row.
    None when the row carries neither a bot `user` nor an association, which
    GitHub's own rows never do."""
    if not isinstance(row, dict):
        return None
    user = row.get("user")
    if isinstance(user, dict) and user.get("type") == "Bot":
        return True
    association = row.get("author_association")
    if not isinstance(association, str):
        return None
    return association.upper() in TRUSTED_ASSOCIATIONS


def rest_outside(row):
    """Whether a REST row says outright that an outside account wrote it. A
    list that drops unreadable rows reads as every one of them having closed,
    so a reader that elects work drops only on this."""
    return rest_trusted(row) is False


def from_fleet(row):
    """Whether the fleet wrote a REST comment row: the account that owns the
    fleet's repositories, directly or through a GitHub App it owns. Each host
    posts as its own App, so the App is recognized by its owner, not by this
    host's configured id. A person posting through an App is judged by their
    own account. A row that names no author is not the fleet's."""
    if not isinstance(row, dict):
        return False
    author = row.get("user") or {}
    if author.get("type") == "Bot":
        author = (row.get("performed_via_github_app") or {}).get("owner") or {}
    return author.get("login") == FLEET_OWNER


def opened_by_fleet(issue):
    """`from_fleet` for a REST issue row. GitHub leaves
    `performed_via_github_app` null on an issue an App opened, so a bot is
    taken as the fleet's: its owner cannot be read here."""
    if not isinstance(issue, dict):
        return False
    author = issue.get("user") or {}
    return author.get("type") == "Bot" or author.get("login") == FLEET_OWNER


STEWARD_LEDGER_HEADING = "## Steward ledger"


def is_steward_ledger(row):
    """Whether a REST comment row is an umbrella's steward ledger: the
    heading, on a comment the fleet itself wrote. The steward resumes from
    the ledger and rewrites it in place, so another account's is not one."""
    return (from_fleet(row)
            and str(row.get("body") or "").lstrip().startswith(STEWARD_LEDGER_HEADING))


def insider_rows(rows):
    """Comments or reviews, in either spelling, minus each one GitHub marks as
    written by someone who is not the owner, a member or a collaborator. The
    readers that pick the text steering work (a plan, a ruling, a verdict) use
    this. A bot's row goes too: its association reads CONTRIBUTOR or NONE, and
    no fleet daemon writes a plan or a review. A row with no association,
    which GitHub never sends, is kept."""
    def outside(row):
        if not isinstance(row, dict):
            return False
        association = row.get("authorAssociation", row.get("author_association"))
        return isinstance(association, str) and not association_trusted(association)

    return [row for row in rows or () if not outside(row)]


def author_trusted(author, slug):
    """What a `gh --json` `author` object says alone: True for the
    repository's owner or a bot, False for any other login, None when it
    carries no login. A member or collaborator reads False here, because the
    object has no association; `item_trusted` settles one by its REST row."""
    if not isinstance(author, dict):
        return None
    if author.get("is_bot") is True:
        return True
    login = author.get("login")
    if not isinstance(login, str) or not login:
        return None
    return login.lower() == slug.split("/", 1)[0].lower()


def item_trusted(detail, slug, fetch=None):
    """Whether a trusted account opened the issue or pull request a
    `gh --json` view describes. `author` settles the owner and a bot; anyone
    else is settled by `fetch`, which returns the item's REST row or None."""
    if author_trusted(detail.get("author"), slug) is True:
        return True
    return rest_trusted(fetch() if fetch else None) is True


# Bumped when `screen_thread` withholds something it used to pass. A cached
# thread carries the version it was screened at, and one without the current
# version is neither reused by the scout nor printed by a viewer.
THREAD_SCREEN = 1


def mark_screened(detail):
    detail["_screened"] = THREAD_SCREEN


def is_screened(detail):
    return isinstance(detail, dict) and detail.get("_screened") == THREAD_SCREEN


def _withhold(row):
    row["body"] = WITHHELD
    row["withheld"] = True


def _screen_rows(rows, fetch):
    """Withhold each `gh --json` row no trusted account wrote. `fetch` returns
    the same list's REST rows; it is called at most once, and only when an
    association alone leaves a row unsettled."""
    pending = [row for row in rows or ()
               if isinstance(row, dict) and not row.get("withheld")
               and not association_trusted(row.get("authorAssociation"))]
    if not pending:
        return 0
    rest = {}
    for row in (fetch() if fetch else None) or ():
        if isinstance(row, dict) and row.get("node_id"):
            rest[row["node_id"]] = row
    withheld = 0
    for row in pending:
        if rest_trusted(rest.get(row.get("id"))) is True:
            continue
        _withhold(row)
        withheld += 1
    return withheld


def withhold_listing(rows, slug):
    """The rows of a `gh issue list --json ...,author`, with the title and body
    of each one an outside account opened withheld. The row itself stays: a
    reader takes an issue missing from an open list as closed."""
    for row in rows:
        if author_trusted(row.get("author"), slug) is False:
            row["title"] = "(withheld)"
            _withhold(row)
    return rows


def screen_thread(detail, slug, rest=None):
    """Replace, in place, every text of a `gh --json` issue or pull request
    view that no trusted account wrote, and return how many were replaced.

    `rest(path)` reads `repos/<slug>/<path>` as parsed JSON and returns None
    when it cannot; an unsettled text is then withheld. The item's own title
    and body are screened when the view carries either, its `comments` and
    `reviews` as `gh --json` rows, and its `inlineComments` as the REST rows
    they already are. Screening a screened view changes nothing."""
    number = detail.get("number")

    def reader(path):
        return (lambda: rest(path)) if rest else None

    withheld = 0
    if not detail.get("withheld") and ("body" in detail or "title" in detail):
        if not item_trusted(detail, slug, reader(f"issues/{number}")):
            if "title" in detail:
                detail["title"] = "(withheld)"
            _withhold(detail)
            withheld += 1
    withheld += _screen_rows(detail.get("comments"),
                             reader(f"issues/{number}/comments?per_page=100"))
    withheld += _screen_rows(detail.get("reviews"),
                             reader(f"pulls/{number}/reviews?per_page=100"))
    for row in detail.get("inlineComments") or ():
        if isinstance(row, dict) and not row.get("withheld") and rest_trusted(row) is not True:
            _withhold(row)
            withheld += 1
    return withheld
