-- The supervisor's update status: the `key=value` file `ir-launcher` names, and
-- the header text it calls for.

local M = {}

local POLL_SECONDS = 1
local PHRASES = {
    checking = { full = "Checking for an update", short = "checking" },
    updating = { full = "Updating", short = "updating" },
    skipped = { full = "Not updated", short = "not updated" },
    failed = { full = "Update failed", short = "failed" },
    ready = { full = "A newer copy is ready", short = "new copy ready" },
}

-- The widest progress `describe` writes, which the header keeps room for.
local WIDEST_PROGRESS = " 99%, 999 min"

-- " 42%, 3 min" for a build in flight: the percent once the build has printed
-- one, the minutes once one has passed. Empty when the supervisor gave neither.
local function progress(status)
    local percent, seconds = tonumber(status.percent), tonumber(status.elapsed)
    local parts = {}
    if percent then
        parts[#parts + 1] = math.max(0, math.min(99, math.floor(percent))) .. "%"
    end
    if seconds and seconds >= 60 then
        parts[#parts + 1] = math.min(999, math.floor(seconds / 60)) .. " min"
    end
    return #parts > 0 and " " .. table.concat(parts, ", ") or ""
end

-- Unknown keys are ignored, so a newer supervisor can add one. `ir-launcher`
-- finds the progress keys' line in this file before it writes them.
function M.parse(text)
    local status = { state = "", installed = "unknown", source = "unknown", reason = "", log = "", mode = "",
        percent = "", elapsed = "" }
    for line in (text or ""):gmatch("[^\r\n]+") do
        local key, value = line:match("^([%w_]+)=(.*)$")
        if key and status[key] then
            status[key] = value
        end
    end
    return status
end

-- The header row for @p status, or nil when there is nothing to say: `full`
-- and `short` forms of one text, whether a restart applies a staged copy, and
-- the log to offer. An update in flight adds its progress to `full` and gives
-- `widest`, the longest that text grows, so the header is laid out once.
function M.describe(status)
    local phrase = PHRASES[status.state]
    if not phrase then
        return nil
    end
    local failed = status.state == "failed"
    local log = failed and status.log ~= "" and status.log or nil
    local known = status.installed ~= "" and status.installed ~= "unknown"
    if known and status.installed == status.source then
        -- An update requested for local work fails at an unchanged revision.
        return failed and { full = phrase.full, short = phrase.full, ready = false, log = log } or nil
    end
    local copy = known and status.installed:sub(1, 7) or "This copy"
    local full = copy .. " is behind. " .. phrase.full
    local updating = status.state == "updating"
    return {
        full = updating and full .. progress(status) or full,
        widest = updating and full .. WIDEST_PROGRESS or nil,
        short = copy .. " behind, " .. phrase.short,
        ready = status.state == "ready",
        log = log,
    }
end

-- True when @p a and @p b lay the header out alike: only `full` may differ.
local function sameLayout(a, b)
    return a ~= nil and b ~= nil and a.widest ~= nil and a.widest == b.widest and
        a.short == b.short and a.ready == b.ready and a.log == b.log
end

-- @p failedLog is the log `--update-failed` names, or nil. Its row stands only
-- until a status file is read.
function M.new(failedLog)
    local row = failedLog and {
        full = "Update failed. Previous version",
        short = "Update failed",
        ready = false,
        log = failedLog,
    } or nil
    return { text = nil, row = row, polledAt = nil }
end

-- Reads the file through @p read at most once a second, or on every call with
-- @p every. Returns the parsed status when its text changed, else nil; and
-- true with it when the new row needs only its `full` text redrawn.
function M.poll(self, now, every, read)
    if not every and self.polledAt and now - self.polledAt < POLL_SECONDS then
        return nil
    end
    self.polledAt = now
    local text = read()
    if not text or text == self.text then
        return nil
    end
    self.text = text
    local status = M.parse(text)
    local before = self.row
    self.row = M.describe(status)
    self.windowsShortcut = status.mode == "windows"
    return status, sameLayout(before, self.row)
end

return M
