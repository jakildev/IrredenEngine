-- The branch chooser of the nested checkouts: one checkout at a time, its
-- branches newest first with their ages, what the selected one is or why it
-- cannot be switched to, and the buttons that ask the supervisor to switch. It
-- fills the details pane, opened from the header or from Settings.

local Checkouts = require("checkouts")
local L = require("launcher_layout")
local Scroll = require("scroll")
local WidgetList = require("widget_list")

local M = {}

local SMALL = IRText.Size.SMALL
local MARK = "> "

-- @p widgets is the owning panel's list; the rows have one of their own, so a
-- scroll keeps the hit region under the pointer.
function M.new(widgets)
    return { widgets = widgets, rows = {}, scroll = {}, chosen = {} }
end

function M.close(page)
    WidgetList.clear(page.rows)
    page.picker, page.record = nil, nil
    page.scroll.rect = nil
end

local function add(page, id)
    page.widgets[#page.widgets + 1] = id
    return id
end

-- The age, and the most telling notes every row has room for beside twelve
-- columns of its name.
local function columns(app, record, width)
    local ages, ageW = {}, 0
    for index, branch in ipairs(record.options) do
        ages[index] = Checkouts.age(record.facts[branch].time, app.now())
        ageW = math.max(ageW, L.width(ages[index]))
    end
    local name = L.width(MARK) + 12 * L.width("M")
    for _, short in ipairs({ false, true }) do
        local notes, noteW = {}, 0
        for index, branch in ipairs(record.options) do
            notes[index] = Checkouts.notes(record, branch, short)
            noteW = math.max(noteW, L.width(notes[index]))
        end
        if name + noteW + ageW + 12 <= width then
            return ages, ageW, notes, noteW
        end
    end
    return ages, ageW, {}, 0
end

local function drawRows(app, page)
    local record, c, widgets = page.record, page.layout, page.rows
    WidgetList.clear(widgets)
    Scroll.thumb(page.scroll, widgets)
    local r = page.scroll.rect
    local width = r.w - (page.scroll.track and 12 or 0)
    local ages, ageW, notes, noteW = columns(app, record, width)
    local nameW = width - ageW - 6 - (noteW > 0 and noteW + 6 or 0)
    for slot = 1, math.min(c.rows, #record.options) do
        local index = page.scroll.offset + slot
        local branch = record.options[index]
        local y = r.y + (slot - 1) * c.rowStep
        local selected = branch == page.branch
        local color = selected and L.accent or
            (branch ~= record.branch and Checkouts.refusal(record, branch) and L.muted) or nil
        -- Without the note column the default branch is starred.
        local name = branch .. (noteW == 0 and branch == record.default and " *" or "")
        widgets[#widgets + 1] = IRGui.makeLabel(r.x, y + 3,
            (selected and MARK or "  ") .. L.fitTail(name, nameW - L.width(MARK)), color, SMALL)
        if noteW > 0 and notes[index] ~= "" then
            widgets[#widgets + 1] = IRGui.makeLabel(r.x + nameW + 6, y + 3, notes[index], L.muted, SMALL)
        end
        widgets[#widgets + 1] = IRGui.makeLabel(r.x + width - L.width(ages[index]), y + 3,
            ages[index], L.muted, SMALL)
        local region = IRGui.makeHitRegion(r.x, y, width, c.rowStep, {
            onClick = function()
                page.chosen[record.id] = branch
                app.showSettings()
            end,
        })
        IRGui.setCoversBelow(region, true)
        widgets[#widgets + 1] = WidgetList.mark("checkoutRow" .. slot - 1, region)
    end
end

-- What the pane says of the selected branch, and of the default one when the
-- button for it is off for a reason of its own.
local function remarks(app, record, branch)
    local refusal = Checkouts.refusal(record, branch)
    local age = branch and record.facts[branch] and Checkouts.age(record.facts[branch].time, app.now()) or ""
    local first
    if refusal and branch ~= record.branch then
        first = { text = "Unavailable: " .. refusal, color = L.warning }
    elseif record.blocked ~= "" then
        first = { text = "No switch: " .. record.blocked, color = L.warning }
    else
        local parts = { branch or "" }
        if age ~= "" then parts[#parts + 1] = age == "now" and "just now" or age .. " old" end
        local notes = branch and Checkouts.notes(record, branch) or ""
        if notes ~= "" then parts[#parts + 1] = notes end
        first = { text = table.concat(parts, ", "), color = L.muted }
    end
    local default = Checkouts.defaultRefusal(record)
    if default and record.default ~= record.branch and default ~= refusal and default ~= record.blocked then
        return first, { text = "Default unavailable: " .. default, color = L.warning }
    end
    return first
end

-- Shows the checkout last picked by name, so a report that drops or reorders
-- checkouts keeps it.
function M.show(app, page, c)
    local records, chosen, ids = app.checkouts.records, 1, {}
    for index, record in ipairs(records) do
        ids[index] = record.id
        if record.id == page.id then
            chosen = index
        end
    end
    local record = records[chosen]
    if page.id ~= record.id then page.scroll.offset = 0 end
    page.id, page.ids, page.index, page.record, page.layout = record.id, ids, chosen, record, c
    local branch = page.chosen[record.id]
    page.branch = branch and record.facts[branch] and branch or record.branch
    if c.picker then
        local p = c.picker
        page.picker = add(page, WidgetList.mark("checkoutPick",
            IRGui.makeDropdown(p.x, p.y, p.w, p.h, L.dropdownItems(ids, p.w), chosen, p.h, SMALL)))
    end
    local first, second = remarks(app, record, page.branch)
    local caption = { text = (c.picker and "" or record.id .. "  ") .. Checkouts.place(record) .. "  " ..
        Checkouts.describe(record) }
    -- With no line to spare for them, a reason takes the caption's.
    if #c.remarks == 0 and first.color == L.warning then caption = first end
    add(page, IRGui.makeLabel(c.caption.x, c.caption.y, L.fit(caption.text, c.caption.w), caption.color, SMALL))
    Scroll.bind(page.scroll, page.widgets, c.list, #record.options, c.rows)
    drawRows(app, page)
    for index, remark in ipairs({ first, second }) do
        local at = c.remarks[index]
        if at then
            add(page, IRGui.makeLabel(at.x, at.y, L.fit(remark.text, c.caption.w), remark.color, SMALL))
        end
    end
    local function button(name, r, refusal, target)
        if not r then return end
        local id = add(page, WidgetList.mark(name, IRGui.makeButton(r.x, r.y, r.w, r.h, r.text, function()
            app.switchCheckout(record.id, target)
        end, SMALL)))
        IRGui.setDisabled(id, refusal ~= nil)
    end
    button("checkoutSwitch", c.switch, Checkouts.refusal(record, page.branch), page.branch)
    button("checkoutDefault", c.default, Checkouts.defaultRefusal(record), record.default)
    if IRTest then
        local shown = {}
        for index, option in ipairs(record.options) do
            shown[index] = option .. " " .. Checkouts.age(record.facts[option].time, app.now()) .. " " ..
                Checkouts.notes(record, option)
        end
        IRTest.report("checkouts", string.format("%d:%s:%s:%d", #records, record.id,
            record.branch, #record.options))
        IRTest.report("checkoutBranches", table.concat(shown, "|"))
        IRTest.report("checkoutSelected", page.branch)
        IRTest.report("checkoutRemarks", first.text .. "|" .. (second and second.text or ""))
        IRTest.report("checkoutButtons", (Checkouts.refusal(record, page.branch) and "off" or "on") .. "|" ..
            (Checkouts.defaultRefusal(record) and "off" or "on"))
    end
end

-- Opens the page on @p id's branches the next time it is shown.
function M.pick(page, id)
    page.id, page.scroll.offset = id, 0
    page.chosen[id] = nil
end

-- Returns true when another checkout was picked, which the page must be shown
-- again for.
function M.poll(page)
    if not page.picker then
        return false
    end
    local index = IRGui.dropdownSelected(page.picker)
    if index == page.index or index <= 0 then
        return false
    end
    M.pick(page, page.ids[index])
    return true
end

-- The open picker covers the rows, so the wheel is its own.
function M.scrollInput(app, page)
    if not page.record or (page.picker and IRGui.isDropdownOpen(page.picker)) then
        return
    end
    if Scroll.poll(page.scroll) then
        drawRows(app, page)
    end
end

return M
