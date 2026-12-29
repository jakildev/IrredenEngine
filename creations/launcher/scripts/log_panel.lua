-- Bottom zone: a 2000-line ring of tool output and launcher events, a
-- window of label rows over it, and the last hand-off result. The view
-- follows the tail until it is scrolled up; new lines then leave it where
-- it is.

local L = require("launcher_layout")
local Scroll = require("scroll")
local WidgetList = require("widget_list")

local M = {}

local RING = 2000
local SMALL = IRText.Size.SMALL

local function maxScroll(log)
    return math.max(0, log.count - L.log.rows)
end

function M.new(app)
    local log = {
        lines = {}, head = 0, count = 0, scroll = 0, labels = {}, widgets = {}, dirty = true,
    }
    log.panel = WidgetList.mark("logPanel",
        IRGui.makePanel(L.log.x, L.log.y, L.log.w, L.log.h, "Activity"))
    M.reflow(log, app)
    return log
end

function M.reflow(log, app)
    WidgetList.clear(log.widgets)
    WidgetList.title(log.panel, "Activity", L.log.w)
    log.labels, log.result = {}, nil
    if L.log.result then
        log.result = IRGui.makeLabel(L.log.result.x, L.log.result.y,
            L.fit(log.lastResult or "Ready", L.log.width), L.accent, SMALL)
        log.widgets[#log.widgets + 1] = log.result
    end
    local list = { x = L.log.left, y = L.log.lineTop, w = L.log.width, h = L.log.rows * L.log.lineStep }
    Scroll.frame(log.widgets, list)
    log.placed = list
    log.dirty = true
    for row = 1, L.log.rows do
        log.labels[row] = IRGui.makeLabel(
            L.log.left, L.log.lineTop + (row - 1) * L.log.lineStep, "", L.muted, SMALL)
        log.widgets[#log.widgets + 1] = log.labels[row]
    end
    log.scroll = math.min(log.scroll, maxScroll(log))
    if not L.log.open then return end
    local half = math.max(1, math.floor(L.log.rows / 2))
    log.widgets[#log.widgets + 1] = IRGui.makeButton(
        L.log.up.x, L.log.up.y, L.log.up.w, L.log.up.h, "Up", function()
        log.scroll = math.min(log.scroll + half, maxScroll(log))
        log.dirty = true
    end, SMALL)
    log.widgets[#log.widgets + 1] = IRGui.makeButton(
        L.log.down.x, L.log.down.y, L.log.down.w, L.log.down.h, "Down", function()
        log.scroll = math.max(0, log.scroll - half)
        log.dirty = true
    end, SMALL)
    log.widgets[#log.widgets + 1] = IRGui.makeButton(
        L.log.tail.x, L.log.tail.y, L.log.tail.w, L.log.tail.h, "Latest", function()
        log.scroll = 0
        log.dirty = true
    end, SMALL)
    local open = L.log.open
    log.widgets[#log.widgets + 1] = IRGui.makeButton(
        open.x, open.y, open.w, open.h, "Open log",
        function() app.openLogInEditor() end, SMALL)
    log.placed = { x = open.x, y = open.y, w = open.w, h = open.h }
end

function M.append(log, line)
    log.head = log.head % RING + 1
    log.lines[log.head] = line
    if log.count < RING then
        log.count = log.count + 1
    end
    if log.scroll > 0 then
        log.scroll = math.min(log.scroll + 1, maxScroll(log))
    end
    log.dirty = true
end

-- Line @p index of the ring, 1 being the oldest kept line.
function M.line(log, index)
    return log.lines[(log.head - log.count + index - 1) % RING + 1]
end

function M.text(log)
    local parts = {}
    for index = 1, log.count do
        parts[index] = M.line(log, index)
    end
    return table.concat(parts, "\n") .. "\n"
end

function M.setResult(log, text)
    log.lastResult = "Last run   " .. text
    if log.result then
        local shown = L.fit(log.lastResult, L.log.width)
        IRGui.setLabelText(log.result, shown)
        if IRTest then
            IRTest.report("lastRunShown", shown)
        end
    end
end

function M.render(log)
    if not log.dirty then
        return
    end
    log.dirty = false
    local last = log.count - log.scroll
    local first = math.max(1, last - L.log.rows + 1)
    for row = 1, L.log.rows do
        local index = first + row - 1
        local text = ""
        if index <= last then
            text = L.fit(M.line(log, index), L.log.width)
        end
        IRGui.setLabelText(log.labels[row], text)
    end
end

return M
