-- The supervisor's nested checkouts: the `key=value` file `ir-launcher` names
-- in IR_SUPERVISOR_CHECKOUTS, what changed between two reads of it, and the
-- text that shows it. A nested checkout is a creations/<name> directory
-- with a repository of its own. Only the supervisor runs git: this module
-- reads its report and picks the branch a switch request names.

local M = {}

local POLL_SECONDS = 1
local PHRASES = {
    unknown = "Checking",
    current = "Up to date",
    advanced = "Updated",
    skipped = "Not updated",
}
local FIELDS = { branch = true, revision = true, state = true, reason = true, follows = true, blocked = true }

-- A `checkout=` line opens a record; a `notice=` line ahead of the first one
-- is the outcome of the last switch request. An `option=` line names a branch
-- and the `option_<fact>=` lines after it describe it; `default=` and
-- `default_<fact>=` do the same for origin's default branch, which need not be
-- an option. Facts are kept by branch name, apart from the names, and are all
-- absent from an older supervisor's report. The default's stay its own: a local
-- branch of that name can be an option when origin's is gone. Unknown keys are
-- ignored, so a newer supervisor can add one.
function M.parse(text)
    local parsed = { notice = "", records = {} }
    local record, kind, facts
    for line in (text or ""):gmatch("[^\r\n]+") do
        local key, value = line:match("^([%w_]+)=(.*)$")
        if key == "checkout" then
            record = { id = value, branch = "", revision = "", state = "unknown", reason = "", follows = "",
                blocked = "", options = {}, facts = {} }
            parsed.records[#parsed.records + 1] = record
            kind = nil
        elseif record and (key == "option" or key == "default") then
            kind, facts = key, {}
            if key == "option" then
                record.options[#record.options + 1] = value
                record.facts[value] = facts
            else
                record.default, record.defaultFacts = value, facts
                record.facts[value] = record.facts[value] or facts
            end
        elseif kind and key and key:sub(1, #kind + 1) == kind .. "_" then
            facts[key:sub(#kind + 2)] = value
        elseif key == "notice" and not record then
            parsed.notice = value
        elseif record and FIELDS[key] then
            record[key] = value
        end
    end
    return parsed
end

-- What the last refresh did with @p record, as one line.
function M.describe(record)
    local phrase = PHRASES[record.state] or PHRASES.unknown
    if record.state == "advanced" then
        return phrase .. " to " .. record.revision:sub(1, 7)
    end
    if record.reason == "" then
        return phrase
    end
    if record.state == "skipped" then
        return phrase .. ": " .. record.reason
    end
    if record.state == "current" then
        return phrase .. ", " .. record.reason
    end
    return record.reason:sub(1, 1):upper() .. record.reason:sub(2)
end

-- The branch @p record is on, and whose commits it shows when they are not its
-- own local branch's.
function M.place(record)
    if record.branch == "" then
        return "no branch"
    end
    return record.branch .. (record.follows == "origin" and " (origin)" or "")
end

-- Each name is one line of the request file, of which the supervisor reads
-- at most 1024 bytes.
local REQUEST_VALUE_MAX = 400

local function fitsRequest(value)
    return value ~= "" and #value <= REQUEST_VALUE_MAX and not value:find("%c")
end

local function refusalOf(record, branch, facts)
    if not facts then
        return "choose a branch it offers"
    end
    if branch == record.branch and not facts.moved then
        return "choose a branch it is not on"
    end
    if record.blocked ~= "" then
        return record.blocked
    end
    if facts.refusal then
        return facts.refusal
    end
    if not (fitsRequest(record.id) and fitsRequest(branch)) then
        return "that name cannot go in a request"
    end
    return nil
end

-- Why @p record cannot be asked onto @p branch, or nil when it can. Branches go
-- by name and never by position: a report can reorder them while they are on
-- screen. `moved` marks the followed branch when choosing it again would still
-- change the checkout.
function M.refusal(record, branch)
    return refusalOf(record, branch, branch and record.facts[branch])
end

-- Why @p record cannot be returned to origin's default branch, or nil.
function M.defaultRefusal(record)
    if not record.default then
        return "origin's default branch is not known"
    end
    return refusalOf(record, record.default, record.defaultFacts)
end

local AGES = { { 31536000, "y" }, { 604800, "w" }, { 86400, "d" }, { 3600, "h" }, { 60, "m" } }

-- How long before @p now the commit time @p stamp was, in its largest unit; a
-- time in the future reads as now, and no time as nothing.
function M.age(stamp, now)
    local seconds = tonumber(stamp) and tonumber(stamp) > 0 and now - tonumber(stamp)
    if not seconds then
        return ""
    end
    for _, unit in ipairs(AGES) do
        if seconds >= unit[1] then
            return math.floor(seconds / unit[1]) .. unit[2]
        end
    end
    return "now"
end

-- What sets @p branch apart, in full or, with @p short, in a word for each.
function M.notes(record, branch, short)
    local facts, notes = record.facts[branch] or {}, {}
    if branch == record.default then
        notes[#notes + 1] = "default"
    end
    if facts.held then
        notes[#notes + 1] = short and "held" or "held by a worktree"
    end
    if facts.differs then
        notes[#notes + 1] = (short and "" or "uses ") .. (facts.tip == "origin" and "origin" or "local")
    end
    return table.concat(notes, ", ")
end

function M.new()
    return { text = nil, polledAt = nil, records = {}, byId = {}, notice = "" }
end

-- Reads the file through @p read at most once a second, or on every call with
-- @p every. Returns nil when its text is unchanged, else what the change
-- calls for: `rescan` when a checkout's files moved (a revision or branch
-- changed, or a checkout came or went) since the read before, and `lines`
-- for the log. The first read never asks for a rescan: the catalog is read
-- after it.
function M.poll(self, now, every, read)
    if not every and self.polledAt and now - self.polledAt < POLL_SECONDS then
        return nil
    end
    self.polledAt = now
    local text = read()
    if not text or text == self.text then
        return nil
    end
    local first = self.text == nil
    self.text = text
    local parsed = M.parse(text)
    local change = { rescan = false, lines = {} }
    if parsed.notice ~= "" and parsed.notice ~= self.notice then
        change.lines[#change.lines + 1] = "CHECKOUT " .. parsed.notice
    end
    self.notice = parsed.notice
    local byId = {}
    for _, record in ipairs(parsed.records) do
        byId[record.id] = record
        local old = self.byId[record.id]
        local moved = not old or old.revision ~= record.revision or old.branch ~= record.branch
        if moved and not first then
            change.rescan = true
        end
        local told = record.state == "skipped" or record.state == "advanced"
        if told and (moved or old.state ~= record.state or old.reason ~= record.reason) then
            change.lines[#change.lines + 1] = "CHECKOUT " .. record.id .. ": " .. M.describe(record)
        end
    end
    for id in pairs(self.byId) do
        if not byId[id] then
            change.rescan = true
        end
    end
    self.records, self.byId = parsed.records, byId
    return change
end

return M
