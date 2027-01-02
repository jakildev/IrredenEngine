-- Left zone: the catalog tree. Groups come from each manifest's slash-path
-- `group`; favourites float to a pinned group at the top and invalid or
-- manifest-less directories to a trailing Unsorted group. With multiple roots,
-- each gets a top-level group. A filter keeps matching rows' ancestors open
-- without changing saved folds.

local L = require("launcher_layout")
local Scroll = require("scroll")
local WidgetList = require("widget_list")

local M = {}

local SMALL = IRText.Size.SMALL
local FAVOURITES = "\1favourites"
local UNSORTED = "\1unsorted"
local ROOT_GROUP = "\3"
local SHORT_TIER = { showcase = "show", example = "ex", fixture = "fix" }

local function lower(text)
    return string.lower(text or "")
end

function M.displayName(creation)
    if creation.manifest then
        return creation.manifest.name
    end
    local tail = creation.dir:match("([^/]+)$") or creation.dir
    if creation.error then
        return tail .. " (INVALID)"
    end
    return tail .. " (NO MANIFEST)"
end

function M.matchingTarget(creation, filter)
    local needle = lower(filter)
    if needle == "" or not creation.manifest then return nil end
    for index, target in ipairs(creation.manifest.targets) do
        if lower(target.name):find(needle, 1, true) or
            lower(target.display):find(needle, 1, true) then
            return index
        end
    end
end

local function isFixtureTarget(creation, index)
    local target = creation.manifest and creation.manifest.targets[index]
    return target ~= nil and target.tier == "fixture"
end

function M.isFixture(creation)
    local targets = creation.manifest and creation.manifest.targets
    if not targets or #targets == 0 then
        return false
    end
    for index = 1, #targets do
        if not isFixtureTarget(creation, index) then
            return false
        end
    end
    return true
end

local function hiddenByDefault(creation)
    return M.isFixture(creation) and creation.manifest.group ~= "perf"
end

function M.hiddenCount(app)
    if app.settings.showFixtures then
        return 0
    end
    local count = 0
    for _, creation in ipairs(app.creations) do
        if hiddenByDefault(creation) then
            count = count + 1
        end
    end
    return count
end

-- Indices of the targets the details pane lists. A fixture target of a creation
-- that also has others is listed while fixtures show or while it is @p selected,
-- so a search that lands on one can still run it.
function M.listedTargets(creation, showFixtures, selected)
    local all = showFixtures or M.isFixture(creation)
    local listed = {}
    for index = 1, #creation.targets do
        if all or index == selected or not isFixtureTarget(creation, index) then
            listed[#listed + 1] = index
        end
    end
    return listed
end

function M.defaultTarget(creation, showFixtures)
    return M.listedTargets(creation, showFixtures)[1] or 1
end

-- The first target's tier, marked `+` when another target differs from it.
function M.badge(creation)
    local targets = creation.manifest and creation.manifest.targets
    local tier = targets and targets[1] and targets[1].tier or ""
    if tier == "" then
        return ""
    end
    for _, target in ipairs(targets) do
        if target.tier ~= tier then
            return tier .. "+"
        end
    end
    return tier
end

local function matches(creation, needle)
    if needle == "" then
        return true
    end
    local manifest = creation.manifest
    local haystack
    if manifest then
        local words = { manifest.name, manifest.description, manifest.kind,
            manifest.group, creation.dir, table.concat(manifest.tags, " "), manifest.tier }
        for _, target in ipairs(manifest.targets or {}) do
            words[#words + 1] = target.tier
        end
        haystack = table.concat(words, "\n")
        if M.matchingTarget(creation, needle) then return true end
    else
        haystack = creation.dir
    end
    return lower(haystack):find(needle, 1, true) ~= nil
end

local function newNode(name, path)
    return { name = name, path = path, groups = {}, groupNames = {}, creations = {} }
end

local function insert(root, creation)
    local node = root
    local group = creation.manifest.group or ""
    local path = ""
    for part in group:gmatch("[^/]+") do
        path = path == "" and part or (path .. "/" .. part)
        local child = node.groups[part]
        if not child then
            child = newNode(part, path)
            node.groups[part] = child
            node.groupNames[#node.groupNames + 1] = part
        end
        node = child
    end
    node.creations[#node.creations + 1] = creation
end

local function byName(a, b)
    return lower(M.displayName(a)) < lower(M.displayName(b))
end

local function countMatching(node, needle)
    local count = 0
    for _, creation in ipairs(node.creations) do
        if matches(creation, needle) then
            count = count + 1
        end
    end
    for _, name in ipairs(node.groupNames) do
        count = count + countMatching(node.groups[name], needle)
    end
    return count
end

local groupOrder = { editors = 1, projects = 2 }
local function byGroup(a, b)
    local left, right = groupOrder[a] or 3, groupOrder[b] or 3
    if left ~= right then
        return left < right
    end
    return a < b
end

-- Appends the visible rows of @p node's subtree at @p depth; @p root
-- qualifies each group's fold key.
local function emit(view, rows, node, depth, needle, root)
    table.sort(node.groupNames, node.path == "" and byGroup or nil)
    for _, name in ipairs(node.groupNames) do
        local child = node.groups[name]
        if countMatching(child, needle) > 0 then
            local key = root .. "\2" .. child.path
            local collapsed = needle == "" and view.collapsed[key] == true
            rows[#rows + 1] = { kind = "group", name = name, path = key, depth = depth,
                                collapsed = collapsed }
            if not collapsed then
                emit(view, rows, child, depth + 1, needle, root)
            end
        end
    end
    table.sort(node.creations, byName)
    for _, creation in ipairs(node.creations) do
        if matches(creation, needle) then
            rows[#rows + 1] = { kind = "creation", creation = creation, depth = depth }
        end
    end
end

local function emitPinned(view, rows, name, path, creations, needle, depth)
    local visible = {}
    for _, creation in ipairs(creations) do
        if matches(creation, needle) then
            visible[#visible + 1] = creation
        end
    end
    if #visible == 0 then
        return
    end
    table.sort(visible, byName)
    local collapsed = needle == "" and view.collapsed[path] == true
    rows[#rows + 1] = { kind = "group", name = name, path = path, depth = depth,
                        collapsed = collapsed, pinned = true }
    if not collapsed then
        for _, creation in ipairs(visible) do
            rows[#rows + 1] = { kind = "creation", creation = creation, depth = depth + 1,
                                pinned = true }
        end
    end
end

-- One root's groups, then its Unsorted group, at @p depth.
local function emitRoot(view, rows, root, creations, needle, depth)
    local tree = newNode("", "")
    local unsorted = {}
    for _, creation in ipairs(creations) do
        if creation.manifest then
            insert(tree, creation)
        else
            unsorted[#unsorted + 1] = creation
        end
    end
    emit(view, rows, tree, depth, needle, root)
    emitPinned(view, rows, "UNSORTED", root .. "\2" .. UNSORTED, unsorted, needle, depth)
end

-- The creations the tree draws from: a typed filter reaches the hidden ones.
local function searchable(app, needle)
    if needle ~= "" or app.settings.showFixtures then
        return app.creations
    end
    local creations = {}
    for _, creation in ipairs(app.creations) do
        if not hiddenByDefault(creation) then
            creations[#creations + 1] = creation
        end
    end
    return creations
end

local function buildRows(app, view)
    local favourites, byRoot = {}, {}
    local needle = lower(view.needle)
    local all = searchable(app, needle)
    for _, creation in ipairs(all) do
        byRoot[creation.root] = byRoot[creation.root] or {}
        table.insert(byRoot[creation.root], creation)
        if app.settings.favourites[creation.dir] then
            favourites[#favourites + 1] = creation
        end
    end
    local rows = {}
    emitPinned(view, rows, "FAVOURITES", FAVOURITES, favourites, needle, 0)
    local roots = app.rootList()
    if #roots < 2 then
        emitRoot(view, rows, roots[1], all, needle, 0)
        return rows
    end
    for _, root in ipairs(roots) do
        local creations = byRoot[root] or {}
        local count = 0
        for _, creation in ipairs(creations) do
            count = count + (matches(creation, needle) and 1 or 0)
        end
        if count > 0 then
            local key = ROOT_GROUP .. root
            local collapsed = needle == "" and view.collapsed[key] == true
            rows[#rows + 1] = { kind = "group", name = root, path = key, depth = 0,
                                collapsed = collapsed }
            if not collapsed then
                emitRoot(view, rows, root, creations, needle, 1)
            end
        end
    end
    return rows
end

local function rowText(app, row)
    local indent = string.rep(" ", row.depth * 2)
    if row.kind == "group" then
        return indent .. (row.collapsed and "+ " or "- ") .. row.name
    end
    local marker = app.selectedDir == row.creation.dir and "> " or "  "
    return indent .. marker .. M.displayName(row.creation)
end

-- The tier label a row has room for and the width left to its text, given
-- @p prefixW of indent and marker: the whole word beside the whole text, else
-- the short one, cutting the name only while eight columns of it remain.
local function fitBadge(badge, text, prefixW, width)
    if badge == "" then
        return "", width
    end
    local spare = width - L.width(text, L.heading) - 4
    if L.width(badge) <= spare then
        return badge, width - L.width(badge) - 4
    end
    local short = badge:gsub("%a+", SHORT_TIER)
    local room = width - L.width(short) - 4
    if L.width(short) <= spare or room - prefixW >= L.width("M", L.heading) * 8 then
        return short, room
    end
    return "", width
end

local function report(app, view)
    if not IRTest then
        return
    end
    local parts, count = {}, 0
    for index, row in ipairs(view.rows) do
        if row.kind == "group" then
            parts[index] = "G:" .. row.name
        else
            parts[index] = "C:" .. M.displayName(row.creation)
            if not row.pinned then
                count = count + 1
            end
        end
    end
    IRTest.report("tree", table.concat(parts, "|"))
    IRTest.report("treeCreations", tostring(count))
    IRTest.report("hiddenFixtures", tostring(M.hiddenCount(app)))
    IRTest.report("filter", view.needle)
end

function M.new(app)
    local view = { rows = {}, widgets = {}, chrome = {}, collapsed = {}, scroll = 0, needle = "" }
    view.panel = WidgetList.mark("treePanel",
        IRGui.makePanel(L.tree.x, L.tree.y, L.tree.w, L.tree.h, "Creations"))
    M.reflow(app, view)
    return view
end

function M.reflow(app, view)
    local current = view.filter and IRGui.textInputValue(view.filter) or view.needle
    WidgetList.clear(view.chrome)
    WidgetList.title(view.panel, "Creations", L.tree.w)
    local f = L.tree.filter
    view.chrome[#view.chrome + 1] = IRGui.makeLabel(
        L.tree.x + 8, f.y + 6, "Search", L.muted, L.body)
    local key = L.tree.key
    view.chrome[#view.chrome + 1] = WidgetList.mark("filterKey", IRGui.makeLabel(
        key.x, key.y, L.whole({ IRLauncher.shortcut("Filter") }, key.w), L.accent, L.body))
    view.filter = WidgetList.mark("filter", IRGui.makeTextInput(f.x, f.y, f.w, f.h, "", 40))
    view.placed = { x = f.x, y = f.y, w = f.w, h = f.h }
    view.chrome[#view.chrome + 1] = view.filter
    IRGui.setTextInputValue(view.filter, current)
    view.chrome[#view.chrome + 1] = IRGui.makeButton(
        L.tree.up.x, L.tree.up.y, L.tree.up.w, L.tree.up.h, L.tree.upText, function()
        view.scroll = math.max(0, view.scroll - L.tree.rows + 1)
        M.rebuild(app, view)
    end, SMALL)
    view.chrome[#view.chrome + 1] = IRGui.makeButton(
        L.tree.down.x, L.tree.down.y, L.tree.down.w, L.tree.down.h, L.tree.downText, function()
        view.scroll = math.min(view.scroll + L.tree.rows - 1, math.max(0, #view.rows - L.tree.rows))
        M.rebuild(app, view)
    end, SMALL)
    view.countLabel = IRGui.makeLabel(L.tree.count.x, L.tree.count.y, "", L.muted, SMALL)
    view.chrome[#view.chrome + 1] = view.countLabel
    local t = L.tree.track
    Scroll.frame(view.chrome, {x=L.tree.x+6, y=t.y, w=L.tree.w-9, h=t.h})
    view.track = IRGui.makeHitRegion(t.x, t.y, t.w, t.h, { zOrder = 2 })
    view.chrome[#view.chrome + 1] = view.track
    view.grab = nil
    M.rebuild(app, view)
end

function M.clearFilter(app, view)
    IRGui.setTextInputValue(view.filter, "")
    view.needle = ""
    view.scroll = 0
    M.rebuild(app, view)
end

-- Rebuilds the tree when the filter text changed since the last frame.
function M.pollFilter(app, view)
    local text = IRGui.textInputValue(view.filter)
    if text ~= view.needle then
        view.needle = text
        view.scroll = 0
        M.rebuild(app, view)
    end
end

-- Keep the hit region alive while the rows and thumb move beneath it.
function M.scrollInput(app, view)
    local tree = L.tree
    local limit = #view.rows - tree.rows
    if limit <= 0 then
        view.grab, view.remainder = nil, 0
        return
    end
    local x, y = IRLauncher.pointer()
    local offset = view.scroll
    if IRGui.isPressed(view.track) then
        local t = tree.track
        local delta = y - view.thumbY
        view.grab = view.grab or (delta >= 0 and delta < view.thumbH and delta or view.thumbH / 2)
        offset = math.floor((y - t.y - view.grab) * limit / (t.h - view.thumbH) + 0.5)
    else
        view.grab = nil
        if x >= tree.x and x < tree.x + tree.w and y >= tree.y and y < tree.y + tree.h then
            local _, wheel = IRInput.scrollOffset()
            local amount = (view.remainder or 0) - wheel * 3
            local rows = amount < 0 and math.ceil(amount) or math.floor(amount)
            view.remainder = amount - rows
            offset = offset + rows
        end
    end
    offset = math.max(0, math.min(offset, limit))
    if offset ~= view.scroll then
        view.scroll = offset
        M.rebuild(app, view)
    end
end

function M.rebuild(app, view)
    WidgetList.clear(view.widgets)
    view.rows = buildRows(app, view)
    view.scroll = math.min(view.scroll, math.max(0, #view.rows - L.tree.rows))
    local t = L.tree.track
    local limit = #view.rows - L.tree.rows
    if limit > 0 then
        view.thumbH = math.max(24, math.floor(t.h * L.tree.rows / #view.rows))
        view.thumbY = t.y + math.floor((t.h - view.thumbH) * view.scroll / limit)
        view.widgets[#view.widgets + 1] = IRGui.makePanel(t.x, t.y, t.w, t.h, "", true, 2)
        local thumb = IRGui.makeButton(t.x, view.thumbY, t.w, view.thumbH, L.thumbCaption(t.w),
            function() end, SMALL)
        IRGui.setCoversBelow(thumb, true)
        view.widgets[#view.widgets + 1] = thumb
    end
    for slot = 1, L.tree.rows do
        local row = view.rows[view.scroll + slot]
        if not row then
            break
        end
        local y = L.tree.rowTop + (slot - 1) * L.tree.rowStep
        local group = row.kind == "group"
        local selected = not group and app.selectedDir == row.creation.dir
        local full = rowText(app, row)
        local prefixW = L.width(string.rep(" ", row.depth * 2 + 2), L.heading)
        local badge, nameW = fitBadge(group and "" or M.badge(row.creation), full, prefixW,
            L.tree.rowTextW)
        local text = L.fit(full, nameW, L.heading)
        local color = group and L.section or (selected and L.accent or nil)
        local label = IRGui.makeLabel(L.tree.x + L.tree.indent, y + 3, text, color, L.heading)
        view.widgets[#view.widgets + 1] = label
        if badge ~= "" then
            local x = L.tree.x + L.tree.indent + L.tree.rowTextW +
                L.width(L.tree.marker, L.heading) - L.width(badge)
            view.widgets[#view.widgets + 1] = IRGui.makeLabel(x,
                y + 3 + math.floor((L.headingH - L.bodyH) / 2), badge, L.muted, SMALL)
        end
        local region = IRGui.makeHitRegion(
            L.tree.x + 2, y, L.tree.w - 17, L.tree.rowStep, {
                onHover = function() IRGui.setLabelText(label, text .. L.tree.marker) end,
                onUnhover = function() IRGui.setLabelText(label, text) end,
                onClick = function()
                    if row.kind == "group" then
                        view.collapsed[row.path] = not view.collapsed[row.path] or nil
                        M.rebuild(app, view)
                    else
                        app.select(row.creation.dir)
                    end
                end,
            })
        IRGui.setCoversBelow(region, true)
        view.widgets[#view.widgets + 1] = WidgetList.mark("treeRow" .. slot - 1, region)
    end
    if #view.rows == 0 then
        view.widgets[#view.widgets + 1] = IRGui.makeLabel(
            L.tree.x + L.tree.indent, L.tree.rowTop,
            L.pick({ "No matching creations", "No matches" }, L.tree.w - 16), L.muted, L.body)
    end
    local shown = math.min(#view.rows, L.tree.rows)
    local range = string.format("%d-%d",
        #view.rows == 0 and 0 or view.scroll + 1, view.scroll + shown)
    IRGui.setLabelText(view.countLabel,
        L.pick({ range .. " of " .. #view.rows, range }, L.tree.count.w))
    report(app, view)
end

return M
