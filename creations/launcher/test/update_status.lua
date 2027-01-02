-- Run with LuaJIT from the repository root.
package.path = "creations/launcher/scripts/?.lua;" .. package.path
local status = require("update_status")

local function row(state, installed, source, extra)
    return status.describe(status.parse("state=" .. state .. "\ninstalled=" .. installed ..
        "\nsource=" .. source .. "\n" .. (extra or "")))
end

local old, new = "1111111aaaa", "2222222bbbb"
for _, state in ipairs({ "checking", "updating", "skipped", "failed", "ready" }) do
    local found = row(state, old, new)
    for _, text in ipairs({ found.full, found.short }) do
        assert(text:find("1111111", 1, true) and text:find("behind", 1, true), text)
    end
    assert(found.ready == (state == "ready"))
    assert((row(state, old, old) ~= nil) == (state == "failed"), state .. " at the source revision")
    assert(row(state, "unknown", new).full:find("^This copy is behind"))
end
assert(row("current", old, new) == nil)
assert(row("a_state_from_later", old, new) == nil)

assert(row("failed", old, new, "log=build-launcher/update.log").log == "build-launcher/update.log")
assert(row("failed", old, new).log == nil)
local same = row("failed", old, old, "log=build-launcher/update.log")
assert(same.full == "Update failed" and same.log == "build-launcher/update.log")
assert(row("skipped", old, new, "log=build-launcher/launch.log").log == nil)

-- The supervisor writes progress only for a copy whose script has this line.
local source = assert(io.open("creations/launcher/scripts/update_status.lua")):read("*a")
assert(source:find('percent = "", elapsed = ""', 1, true), "ir-launcher's live_shows_progress looks for this text")

-- A build in flight adds what the supervisor knows of it, and nothing it does not.
local base = "1111111 is behind. Updating"
assert(row("updating", old, new).full == base)
assert(row("updating", old, new, "percent=42").full == base .. " 42%")
assert(row("updating", old, new, "percent=42\nelapsed=59").full == base .. " 42%")
assert(row("updating", old, new, "percent=42\nelapsed=185").full == base .. " 42%, 3 min")
assert(row("updating", old, new, "elapsed=185").full == base .. " 3 min")
assert(row("updating", old, new, "percent=100\nelapsed=1e9").full == base .. " 99%, 999 min")
assert(row("updating", old, new, "percent=soon\nelapsed=-5").full == base)
assert(row("updating", old, new, "percent=42").short == "1111111 behind, updating")
assert(row("ready", old, new, "percent=42\nelapsed=185").full == "1111111 is behind. A newer copy is ready")
for _, extra in ipairs({ "", "percent=7", "percent=99\nelapsed=59940" }) do
    local found = row("updating", old, new, extra)
    assert(#found.full <= #found.widest and found.widest == row("updating", old, new).widest, extra)
end
assert(row("ready", old, new).widest == nil and row("failed", old, new).widest == nil)

local parsed = status.parse("state=skipped\r\nlater=1\nreason=a=b c\nnot a pair\n")
assert(parsed.state == "skipped" and parsed.reason == "a=b c" and parsed.later == nil)

local reads, text = 0, "state=checking\ninstalled=a\nsource=b\n"
local function read() reads = reads + 1; return text end
local poller = status.new()
assert(status.poll(poller, 10.0, false, read).state == "checking")
assert(status.poll(poller, 10.9, false, read) == nil and reads == 1, "read twice in a second")
assert(status.poll(poller, 11.0, false, read) == nil and reads == 2, "an unchanged file is no news")
text = "state=ready\ninstalled=a\nsource=b\n"
assert(status.poll(poller, 12.0, false, read).state == "ready" and poller.row.ready)
text = nil
assert(status.poll(poller, 13.0, false, read) == nil and poller.row.ready, "a missing file clears nothing")
text = "state=current\ninstalled=b\nsource=b\n"
assert(status.poll(poller, 13.1, true, read).state == "current" and poller.row == nil)

-- Only progress within one update leaves the header's layout alone.
local function feed(body)
    text = body
    return status.poll(poller, 0, true, read)
end
local function layoutKept(body)
    local _, kept = feed(body)
    return kept
end
local updating = "state=updating\ninstalled=a\nsource=b\n"
assert(not layoutKept(updating), "the first updating row is a new layout")
assert(layoutKept(updating .. "percent=12\n") and poller.row.full:find("12%%"))
assert(layoutKept(updating .. "percent=12\nelapsed=60\n") and poller.row.full:find("12%%, 1 min"))
assert(layoutKept("state=updating\ninstalled=a\nsource=c\npercent=12\n"),
    "another source revision changes no text the header shows")
assert(not layoutKept("state=updating\ninstalled=z\nsource=c\n"), "another installed copy is a new row")
assert(not layoutKept("state=ready\ninstalled=z\nsource=c\n"), "ready is a new layout")
assert(not layoutKept("state=ready\ninstalled=z\nsource=d\n"), "a row with no progress is never redrawn in place")
assert(feed("state=current\ninstalled=b\nsource=b\n").state == "current" and poller.row == nil)
assert(not layoutKept(updating), "a row after none is a new layout")
feed("state=current\ninstalled=b\nsource=b\n")

assert(status.new().row == nil)
local banner = status.new("build-launcher/update.log")
assert(banner.row.full:find("^Update failed") and banner.row.log == "build-launcher/update.log")
assert(status.poll(banner, 0, false, function() return nil end) == nil and banner.row.log,
    "without a status file the banner stands")
assert(status.poll(banner, 1, false, read).state == "current" and banner.row == nil,
    "the status file outranks the banner")
text = "mode=windows\nstate=current\nreason=Pulled master to abc1234.\n"
local windows = status.poll(poller, 14.0, true, read)
assert(poller.windowsShortcut and not poller.row and windows.reason == "Pulled master to abc1234.")
print("update_status: ok")
