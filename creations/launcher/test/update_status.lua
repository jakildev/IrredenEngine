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
