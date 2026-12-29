-- Run with LuaJIT from the repository root.
package.path = "creations/launcher/scripts/?.lua;" .. package.path
local checkouts = require("checkouts")

local function file(records, notice)
    local lines = {}
    if notice then lines[#lines + 1] = "notice=" .. notice end
    for _, record in ipairs(records) do
        lines[#lines + 1] = "checkout=" .. record.id
        for _, key in ipairs({ "branch", "revision", "state", "reason" }) do
            lines[#lines + 1] = key .. "=" .. (record[key] or "")
        end
        for _, option in ipairs(record.options or {}) do
            lines[#lines + 1] = "option=" .. option
        end
    end
    return table.concat(lines, "\n") .. "\n"
end

local parsed = checkouts.parse("notice=switched a to b\r\nlater=1\ncheckout=one\nbranch=a=b\nrevision=1111111aaaa\n" ..
    "state=advanced\nreason=\nlater=2\noption=a=b\noption=release\nnot a pair\ncheckout=two\nnotice=ignored\n")
assert(parsed.notice == "switched a to b")
assert(#parsed.records == 2 and parsed.records[1].id == "one" and parsed.records[2].id == "two")
assert(parsed.records[1].branch == "a=b" and parsed.records[1].later == nil, "a value keeps its `=`")
assert(#parsed.records[1].options == 2 and parsed.records[1].options[1] == "a=b")
assert(parsed.records[2].state == "unknown" and #parsed.records[2].options == 0)
assert(#checkouts.parse(nil).records == 0 and #checkouts.parse("").records == 0)
assert(#checkouts.parse("option=orphan\nbranch=orphan\n").records == 0, "a field before any checkout is dropped")

local function describe(state, reason, revision)
    return checkouts.describe({ state = state, reason = reason or "", revision = revision or "" })
end
assert(describe("unknown") == "Checking")
assert(describe("unknown", "not checked: a terminal launch does not fetch") ==
    "Not checked: a terminal launch does not fetch")
assert(describe("current") == "Up to date")
assert(describe("current", "ahead of origin") == "Up to date, ahead of origin")
assert(describe("advanced", "", "2222222bbbb") == "Updated to 2222222")
assert(describe("skipped", "checkout has local changes") == "Not updated: checkout has local changes")
assert(describe("a_state_from_later") == "Checking")

local record = { id = "inner", branch = "main", options = { "main", "feature/demo" } }
assert(checkouts.currentOption(record) == 1)
assert(checkouts.currentOption({ branch = "", options = { "main" } }) == 0, "a detached HEAD selects nothing")
local SAME = "choose a branch it is not on"
local UNFIT = "that name cannot go in a request"
assert(checkouts.refusal(record, 1) == SAME, "the branch it is on is no switch")
assert(checkouts.refusal(record, 2) == nil)
assert(checkouts.refusal(record, 0) == SAME and checkouts.refusal(record, 3) == SAME)
local function named(id, option)
    return checkouts.refusal({ id = id, branch = "main", options = { "main", option } }, 2)
end
assert(named("inner", "feature/x") == nil)
assert(named("inner", string.rep("x", 400)) == nil, "a name of 400 bytes fits")
assert(named("inner", string.rep("x", 401)) == UNFIT, "a longer one does not")
assert(named("inner", "") == UNFIT and named("", "topic") == UNFIT, "an empty name")
assert(named("inner", "a\tb") == UNFIT and named("in\127ner", "topic") == UNFIT, "a control character")

local reads, text = 0, nil
local function read() reads = reads + 1; return text end
local poller = checkouts.new()
assert(checkouts.poll(poller, 1.0, false, read) == nil, "no file is no news")

local one = { id = "one", branch = "main", revision = "1111111", state = "unknown", options = { "main" } }
text = file({ one }, "switched one to main")
local change = checkouts.poll(poller, 10.0, false, read)
assert(change and not change.rescan, "the first read never rescans")
assert(#change.lines == 1 and change.lines[1] == "CHECKOUT switched one to main")
assert(#poller.records == 1)
assert(checkouts.poll(poller, 10.9, false, read) == nil and reads == 2, "read twice in a second")
assert(checkouts.poll(poller, 11.0, false, read) == nil and reads == 3, "an unchanged file is no news")
assert(checkouts.poll(poller, 11.1, true, read) == nil and reads == 4, "`every` reads on each call")

one.state, one.revision = "advanced", "2222222"
text = file({ one }, "switched one to main")
change = checkouts.poll(poller, 12.5, false, read)
assert(change.rescan, "a new revision rescans")
assert(#change.lines == 1 and change.lines[1] == "CHECKOUT one: Updated to 2222222", "the notice is told once")

one.state, one.reason = "skipped", "checkout has local changes"
text = file({ one })
change = checkouts.poll(poller, 14.0, false, read)
assert(not change.rescan, "a new state at the same revision does not rescan")
assert(change.lines[1] == "CHECKOUT one: Not updated: checkout has local changes")

one.state, one.reason = "current", ""
text = file({ one })
change = checkouts.poll(poller, 15.5, false, read)
assert(not change.rescan and #change.lines == 0, "current says nothing")

one.branch = "feature/demo"
text = file({ one })
assert(checkouts.poll(poller, 17.0, false, read).rescan, "a new branch rescans")

local two = { id = "two", branch = "main", revision = "3333333", state = "skipped", reason = "branch is not on origin" }
text = file({ one, two })
change = checkouts.poll(poller, 18.5, false, read)
assert(change.rescan and change.lines[1] == "CHECKOUT two: Not updated: branch is not on origin", "a new checkout rescans")
text = file({ two })
change = checkouts.poll(poller, 20.0, false, read)
assert(change.rescan and #change.lines == 0, "a checkout that went rescans")

local skipped = checkouts.new()
text = file({ two })
change = checkouts.poll(skipped, 1.0, false, read)
assert(not change.rescan and #change.lines == 1, "a skip on the first read is still told")

print("checkouts: OK")
