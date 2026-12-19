-- A list owns a stable hit region while its visible rows and thumb change.
local L = require("launcher_layout")
local M = {}

-- Keep the boundary outside the hit region and behind controls. A frame
-- stays put while row entities are recycled on wheel and thumb input.
function M.frame(widgets, r)
    widgets[#widgets+1] = IRGui.makePanel(r.x-3, r.y-3, r.w+6, r.h+6, "", true, 1)
end

function M.bind(state, widgets, rect, total, visible)
    M.frame(widgets, rect)
    state.rect, state.limit = rect, math.max(0, total - visible)
    state.offset = math.min(state.offset or 0, state.limit)
    state.track = nil
    if state.limit == 0 then return end
    local x = rect.x + rect.w - 9
    state.height = math.max(16, math.floor(rect.h * visible / total))
    state.track = IRGui.makeHitRegion(x, rect.y, 9, rect.h, { zOrder = 2 })
    widgets[#widgets+1] = state.track
end

function M.thumb(state, widgets)
    if not state.track then return end
    local r = state.rect
    local x = r.x + r.w - 9
    state.y = r.y + math.floor((r.h - state.height) * state.offset / state.limit)
    widgets[#widgets+1] = IRGui.makePanel(x, r.y, 9, r.h, "", true, 2)
    widgets[#widgets+1] = IRGui.makeButton(x, state.y, 9, state.height, L.thumbCaption(9),
        function() end, IRText.Size.SMALL)
    IRGui.setCoversBelow(widgets[#widgets], true)
end

function M.poll(state)
    local r = state.rect
    if not r or state.limit <= 0 then return end
    local x, y = IRLauncher.pointer()
    local offset = state.offset
    if state.track and IRGui.isPressed(state.track) then
        local delta = y - state.y
        state.grab = state.grab or (delta >= 0 and delta < state.height and delta or state.height/2)
        offset = math.floor((y-r.y-state.grab) * state.limit / (r.h-state.height) + 0.5)
    else
        state.grab = nil
        if x >= r.x and x < r.x+r.w and y >= r.y and y < r.y+r.h then
            local _, wheel = IRInput.scrollOffset()
            local delta = (state.remainder or 0) - wheel * 2
            local whole = delta < 0 and math.ceil(delta) or math.floor(delta)
            state.remainder = delta - whole
            offset = offset + whole
        end
    end
    offset = math.max(0, math.min(offset, state.limit))
    if offset ~= state.offset then
        state.offset = offset
        return true
    end
end

return M
