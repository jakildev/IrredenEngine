-- Run with LuaJIT from the repository root. Lays the launcher out at text
-- scales 1 to 4 without a GPU: the scale 1 geometry is pinned, and at every
-- scale a control holds its caption and stays inside its leaf.
package.path = "creations/launcher/scripts/?.lua;" .. package.path

local scale = 1
local SMALL = 1
local captionSpec
-- Irreden Mono: half a size wide per character over a 2x1-pixel GUI unit. A
-- `SMALL` caption draws in the 16 px default font. No free-text `measure`: it
-- would read `SMALL` as the lattice glyphs.
IRText = { Size = { SMALL = SMALL }, measureCaption = function(text, spec)
    captionSpec = spec
    local size = spec == SMALL and 16 or spec.size
    return math.floor(#text * size * scale / 4), size * scale
end }
local L = require("launcher_layout")

local function expect(actual, expected, what)
    assert(actual == expected, string.format("%s: %s instead of %s", what, tostring(actual),
        tostring(expected)))
end
local function at(r, what, x, y, w, h)
    expect(string.format("%d,%d,%d,%d", r.x, r.y, r.w or 0, r.h or 0),
        string.format("%d,%d,%d,%d", x, y, w or 0, h or 0), what)
end
local function within(r, x, y, w, h, what)
    assert(r.x >= x and r.y >= y and r.x + r.w <= x + w and r.y + r.h <= y + h,
        string.format("%s: %d,%d,%d,%d leaves %d,%d,%d,%d", what, r.x, r.y, r.w, r.h, x, y, w, h))
end
local function inside(r, leaf, what)
    within(r, leaf.x, leaf.y, leaf.w, leaf.h, what)
end
local function above(upper, lower, what)
    assert(upper <= lower, string.format("%s: %d passes %d", what, upper, lower))
end
-- The runs are side by side, left to right, with a gap.
local function apart(row, what)
    for index = 2, #row do
        assert(row[index - 1].x + row[index - 1].w < row[index].x, what .. " " .. index)
    end
end
local function holds(width, text, padding, what)
    above(L.width(text) + padding, width, what .. " '" .. text .. "'")
end
local function run(position, text, spec, height)
    return { x = position.x, y = position.y, w = L.width(text, spec), h = height }
end

-- The dock tree at its authored splitter positions.
local function place(w, h, treeW, logH)
    local top = L.dockTop
    local middle = h - top - 6 - logH
    L.update({ x = 0, y = top, w = treeW, h = h - top },
        { x = treeW + 6, y = top, w = w - treeW - 6 - 142, h = middle },
        { x = w - 136, y = top, w = 136, h = middle },
        { x = treeW + 6, y = top + middle + 6, w = w - treeW - 6, h = logH })
end

L.width("caption")
expect(captionSpec, SMALL, "an omitted spec")
L.width("caption", L.title)
expect(captionSpec, L.title, "an explicit spec")
L.refreshMetrics()
expect(L.refreshMetrics(), false, "unchanged metrics")
L.updateHeader(640)
expect(L.dockTop, 50, "dock top")
expect(L.header.h, 46, "header height")
at(L.header.name, "name", 10, 11)
at(L.header.product, "product", 60, 13)
at(L.header.hint, "hint", 350, 15)
at(L.header.settings, "settings", 568, 8, 64, 30)
at(L.header.update, "update", 500, 8, 62, 30)
at(L.header.picker, "picker", 136, 9, 200, 28)
local FAILED = { full = "Update failed. Previous version", short = "Update failed", ready = false,
    log = "update.log" }
local READY = { full = "1111111 is behind. A newer copy is ready",
    short = "1111111 behind, new copy ready", ready = true }
L.updateHeader(640, FAILED)
at(L.header.openLog, "openLog", 420, 8, 74, 30)
at(L.header.banner, "banner", 128, 15)
at(L.header.picker, "picker beside the banner", 272, 9, 140, 28)
L.updateHeader(500, FAILED)
expect(L.header.banner.text, FAILED.short, "narrow banner")
L.updateHeader(640, READY)
expect(L.header.banner.text, READY.full, "ready banner")
expect(L.header.updateText, "Restart", "a staged copy")
at(L.header.update, "restart", 500, 8, 62, 30)
expect(L.header.openLog, nil, "no log to open")
L.updateHeader(640, nil, true)
expect(L.header.updateText, "Pull updates", "the Windows shortcut")
at(L.header.update, "pull updates", 468, 8, 94, 30)
at(L.header.picker, "picker beside a pull", 136, 9, 200, 28)
L.updateHeader(1280, nil, true)
expect(L.header.hint, nil, "no hint beside a pull")

at(L.tree.filter, "filter", 48, 76, 144, 28)
at(L.tree.track, "track", 185, 116, 9, 362)
expect(L.tree.rows, 14, "tree rows")
at(L.tree.up, "up", 8, 502, 32, 28)
expect(L.tree.upText .. L.tree.downText, "PrevNext", "footer captions")
at(L.tree.down, "down", 44, 502, 32, 28)
at(L.tree.count, "count", 82, 508, 114)
at(L.details.fav, "favourite", 432, 76, 56, 28)
at(L.details.ide, "ide", 216, 129, 66, 25)
at(L.details.folder, "folder", 285, 129, 48, 25)
at(L.details.dir, "dir", 337, 134, 151)
at(L.details.preset, "preset", 352, 287, 136, 24)
expect(L.details.buttonsY, 498, "launch row")
expect(L.details.statusY, 476, "status")
at(L.settings.editor, "editor", 216, 136, 200, 28)
at(L.settings.save, "save", 216, 238, 48, 28)
at(L.settings.revert, "revert", 270, 238, 56, 28)
at(L.settings.close, "close", 332, 238, 50, 28)
at(L.settings.roots.more, "more", 444, 278, 44, 26)
expect(L.settings.roots.top, 312, "worktrees")
expect(L.assets.tabColumns, 4, "tab columns")
at(L.assets.filter, "file filter", 534, 129, 100, 25)
at(L.assets.preview, "preview", 510, 322, 124, 146)
at(L.assets.ide, "open file", 510, 506, 124, 26)
at(L.log.result, "result", 8, 572)
at(L.log.up, "log up", 8, 686, 34, 26)
at(L.log.tail, "latest", 84, 686, 44, 26)
at(L.log.open, "open log", 564, 686, 68, 26)
expect(L.log.lineTop .. "/" .. L.log.lineStep .. "/" .. L.log.rows, "598/20/4", "log rows")
-- The assets panel docked beside a 230-wide catalog, at the same size.
L.update(L.tree, { x = 504, y = 50, w = 136, h = 488 }, { x = 236, y = 50, w = 262, h = 488 }, L.log)
at(L.assets.preview, "docked preview", 242, 322, 250, 146)

-- The fixtures button sits left of the update, and the hint keeps its place.
L.updateHeader(640, nil, false, { "Fixtures: off (1 hidden)", "Fixtures: off" })
expect(L.header.fixtures.text, "Fixtures: off (1 hidden)", "the full caption")
above(L.header.fixtures.x + L.header.fixtures.w, L.header.update.x, "fixtures left of update")
assert(L.header.hint, "the hint stays beside the fixtures button")
above(L.header.picker.x + L.header.picker.w, L.header.hint.x, "picker before the hint")

expect(L.fit("Launcher", 32), "Launcher", "a run that fits")
expect(L.fit("Launcher!", 32), "Launc...", "head kept")
expect(L.fitTail("Launcher!", 32), "...cher!", "tail kept")
expect(L.fit("caf\195\169s here", 28), "caf...", "whole characters")
expect(L.fit("text", 8), "", "no room for an ellipsis")

local function checkTree(t, what)
    local rowsEnd = t.rowTop + t.rows * t.rowStep
    inside(t, t, what)
    inside(t.filter, t, what .. " filter")
    inside(t.track, t, what .. " track")
    apart({ run({ x = t.x + 8 }, "Search"), t.filter }, what .. " search")
    above(t.filter.y + t.filter.h, t.rowTop - 3, what .. " rows below the filter")
    above(rowsEnd, t.up.y, what .. " rows above the footer")
    above(L.headingH + 3, t.rowStep, what .. " row pitch")
    above(t.x + t.indent + t.rowTextW + L.width(t.marker, L.heading), t.track.x, what .. " row text")
    apart({ t.up, t.down }, what .. " footer")
    above(t.down.x + t.down.w, t.count.x, what .. " count")
    inside(t.down, t, what .. " next")
    holds(t.up.w, t.upText, 0, what)
    holds(t.down.w, t.downText, 0, what)
end

local function checkDetails(d, what)
    local x, w = d.left, d.w - 20
    local name = run(d.name, "M", L.title, L.titleH)
    above(name.y + name.h, d.descriptionY, what .. " name")
    above(d.fav.y + d.fav.h, d.descriptionY, what .. " favourite")
    above(d.descriptionY + L.bodyH, d.ide.y, what .. " description")
    above(d.ide.y + d.ide.h, d.targetsY, what .. " tools")
    above(d.targetsY + L.bodyH + 3, d.targetTop, what .. " target heading")
    above(L.bodyH + 4, d.targetStep, what .. " target pitch")
    above(d.controlH, d.optionStep - 1, what .. " option pitch")
    above(L.bodyH, d.tabH, what .. " tab height")
    above(d.statusY + L.bodyH, d.buttonsY, what .. " status")
    above(d.buttonsY + L.bodyH + 12, d.y + d.h, what .. " launch row")
    above(d.preset.y + d.optionsDy - 5, d.statusY, what .. " option tabs")
    inside(d.fav, d, what .. " favourite")
    inside(d.ide, d, what .. " ide")
    inside(d.folder, d, what .. " folder")
    for _, single in ipairs({ true, false }) do
        local tabs = L.optionTabs(single)
        local captions = single and { "Engine options" } or { "> Target", "> Engine" }
        for index, r in ipairs({ tabs.first, tabs.second }) do
            above(math.min(L.width(captions[index]), w), r.w, what .. " " .. captions[index])
            above(r.x + r.w, w, what .. " option tab")
            above(r.y + d.tabH, tabs.optionsDy - 3, what .. " option rows")
        end
        local last = tabs.second or tabs.first
        if tabs.search then
            holds(tabs.find.w, "Find", 0, what)
            apart({ last, tabs.find }, what .. " find")
            apart({ last, tabs.search, tabs.reset }, what .. " search")
        else
            assert(tabs.reset.y > last.y or tabs.reset.x > last.x + last.w, what .. " reset")
        end
        above(tabs.reset.x + tabs.reset.w, w, what .. " reset")
        above(math.min(L.width("Reset"), w), tabs.reset.w, what .. " reset caption")
        above(tabs.optionsDy, d.optionsDy, what .. " reserved option rows")
    end
    for _, package in ipairs({ true, false }) do
        local captions, places, rows = L.launchButtons(package)
        above(d.buttonsY + (rows - 1) * d.buttonRowStep + L.bodyH + 12, d.y + d.h, what .. " launch rows")
        for index, text in ipairs(captions) do
            local p = places[index]
            above(p.x + p.w, w, what .. " " .. text)
            above(math.min(L.width(text, text == "Run" and L.heading or L.body), w), p.w, what .. " " .. text)
            local before = places[index - 1]
            assert(not before or p.row > before.row or p.x > before.x + before.w, what .. " " .. text)
        end
    end
end

local function checkSources(d, what)
    local none = L.sourceRows(0)
    expect(none.targetTop .. "/" .. none.targets, d.targetTop .. "/" .. d.targets,
        what .. " no sources")
    local block = L.sourceRows(3)
    expect(block.rows, 3, what .. " source rows")
    above(block.top + block.rows * block.step, block.targetsY, what .. " sources above targets")
    above(block.h, block.step, what .. " source pitch")
    above(block.targetTop + d.targetStep, d.statusY, what .. " first target")
    above(block.targetTop + block.targets * d.targetStep + 9 + d.optionsDy - 5, d.statusY,
        what .. " options below the sources")
    expect(L.sourceRows(5).rows, 3, what .. " at most three rows")
end

local function checkSettings(d, what)
    local s = L.settings
    local row = { s.save, s.revert, s.close }
    for index, r in ipairs(row) do
        local before = row[index - 1]
        assert(not before or r.y > before.y or r.x > before.x + before.w, what .. " settings buttons")
        inside(r, d, what .. " settings button")
        above(math.min(L.width(({ "Save", "Revert", "Close" })[index]), d.w - 20), r.w,
            what .. " settings caption")
    end
    inside(s.editor, d, what .. " settings editor")
    above(s.title.y + L.titleH, s.editorLabel.y, what .. " settings title")
    above(s.editorLabel.y + L.bodyH, s.editor.y, what .. " editor label")
    above(s.editor.y + s.editor.h, s.favourites.y, what .. " editor")
    above(s.favourites.y + L.bodyH, s.save.y, what .. " favourites")
    above(s.close.y + s.close.h, s.roots.more.y, what .. " worktree heading")
    above(s.roots.more.y + s.roots.more.h, s.roots.top, what .. " worktree rows")
    holds(s.roots.buttonW, "DROP", 0, what)
end

-- Every control of the nested checkouts page is inside the leaf @p d.
local function checkCheckouts(d, what)
    local s = L.settings
    local none = L.checkoutPage(0)
    expect(none.toggle, nil, what .. " no checkout, no page")
    expect(none.titleW, d.w - 20, what .. " the title keeps the row")
    for count = 1, 5 do
        local c = L.checkoutPage(count)
        local label = string.format("%s %d checkout(s)", what, count)
        inside(c.toggle, d, label .. " page button")
        holds(c.toggle.w, c.toggle.text, 0, label)
        holds(c.toggle.w, "Close", 0, label)
        assert(#c.toggle.text >= 4, label .. " page button has a caption")
        above(d.y + L.titleBar, c.toggle.y, label .. " page button below the title bar")
        above(s.title.x + c.titleW, c.toggle.x - 1, label .. " title beside the page button")
        above(c.toggle.y + c.toggle.h, s.editor.y, label .. " page button over the editor")
        above(c.toggle.y + c.toggle.h, s.editorLabel.y, label .. " page button over the editor label")
        expect(c.picker ~= nil, count > 1, label .. " a picker exactly when there is a choice")
        local top = math.max(s.title.y + L.titleH, c.toggle.y + c.toggle.h)
        if c.picker then
            inside(c.picker, d, label .. " picker")
            above(top + 4, c.picker.y, label .. " title over the picker")
            top = c.picker.y + c.picker.h
        end
        above(top + 4, c.caption.y, label .. " caption")
        above(c.caption.y + L.bodyH + 4, c.list.y, label .. " caption over the rows")
        assert(c.rows >= 1, label .. " shows a branch")
        above(L.bodyH + 3, c.rowStep, label .. " row pitch")
        expect(c.list.h, c.rows * c.rowStep, label .. " rows fill the list")
        inside(c.list, d, label .. " rows")
        local bottom = c.list.y + c.list.h + 3
        for _, at in ipairs(c.remarks) do
            above(bottom, at.y, label .. " remark")
            bottom = at.y + L.bodyH
        end
        above(bottom, c.switch.y, label .. " buttons below the remarks")
        above(math.min(L.width("Switch"), d.w - 20), c.switch.w, label .. " 'Switch'")
        inside(c.switch, d, label .. " button")
        assert(c.default or scale > 2, label .. " offers the default branch")
        if c.default then
            holds(c.default.w, c.default.text, 0, label)
            inside(c.default, d, label .. " default button")
            apart({ c.switch, c.default }, label .. " buttons")
        end
    end
end

local function checkAssets(a, what)
    local rows = math.ceil(#a.tabs / a.tabColumns)
    for _, text in ipairs(a.tabs) do
        holds(a.tabWidth, text, 0, what .. " tab")
    end
    above(a.tabY + rows * a.tabRowStep, a.filter.y, what .. " tabs")
    above(a.left + a.tabColumns * a.tabStep, a.left + a.listWidth + 2, what .. " tab row")
    above(a.filter.y + a.filter.h, a.rowTop - 3, what .. " filter")
    above(a.rowTop + a.rows * a.rowStep + 3, a.count.y, what .. " rows")
    above(a.count.y + L.bodyH, a.metadataTop, what .. " count")
    above(a.metadataTop + L.bodyH, a.preview.y - 3, what .. " metadata")
    inside(a.preview, a, what .. " preview")
    above(40, a.preview.h, what .. " preview height")
    above(a.preview.y + a.preview.h + 3 + a.zoomH, a.ide.y, what .. " zoom row")
    above(a.preview.y + a.lines * a.lineStep + 3, a.ide.y, what .. " text lines")
    inside(a.ide, a, what .. " open file")
    local choices, step, gap = L.zoomChoices(a.preview.w)
    above(#choices * step, a.preview.w + 2, what .. " zoom choices")
    for _, choice in ipairs(choices) do
        holds(step - gap, choice == "Fit" and choice or choice .. "X", 0, what .. " zoom")
    end
end

local function checkLog(l, what)
    local rowsEnd = l.lineTop + l.rows * l.lineStep + 3
    above(L.bodyH, l.lineStep, what .. " log pitch")
    above(l.y + L.titleBar, l.lineTop - 3, what .. " log title")
    above(rowsEnd, l.open and l.open.y or l.y + l.h, what .. " log rows")
    if l.result then
        above(l.result.y + L.bodyH, l.lineTop - 3, what .. " log result")
    end
    if l.open then
        apart({ l.up, l.down, l.tail, l.open }, what .. " log footer")
        holds(l.up.w, "Up", 0, what)
        holds(l.down.w, "Down", 0, what)
        holds(l.tail.w, "Latest", 0, what)
        holds(l.open.w, "Open log", 0, what)
        inside(l.open, l, what .. " open log")
    end
end

local FIXTURES = { "Fixtures: off (12 hidden)", "Fixtures: off" }

local function checkHeader(w, what)
    for _, case in ipairs({ {}, { banner = FAILED }, { banner = READY }, { pull = true },
        { fixtures = FIXTURES }, { banner = FAILED, fixtures = FIXTURES },
        { pull = true, fixtures = FIXTURES } }) do
        local banner = case.banner
        L.updateHeader(w, banner, case.pull, case.fixtures)
        local h = L.header
        local row = { run(h.name, "Irreden", L.title, L.titleH) }
        if h.product then row[2] = run(h.product, "Launcher", L.heading, L.headingH) end
        if h.banner then row[#row + 1] = run(h.banner, h.banner.text, L.body, L.bodyH) end
        row[#row + 1] = h.picker
        if h.hint then row[#row + 1] = run(h.hint, h.hint.text, L.body, L.bodyH) end
        row[#row + 1] = h.fixtures
        if case.fixtures then holds(h.fixtures.w, h.fixtures.text, 0, what .. " fixtures") end
        row[#row + 1] = h.openLog
        row[#row + 1] = h.update
        holds(h.update.w, h.updateText, 0, what .. " update")
        row[#row + 1] = h.settings
        apart(row, what .. " header " .. (banner and banner.short or h.updateText))
        for index, r in ipairs(row) do
            inside(r, h, what .. " header " .. index)
        end
        above(h.h, L.dockTop, what .. " dock tree below the header")
    end
end

local LONG = string.rep("checkout", 8)
local function entries(count, long)
    local list = {}
    for index = 1, count do
        list[index] = { name = (long and LONG or "nested") .. index,
            branch = long and "feature/" .. string.rep("branch-", 12) .. index or "main" }
    end
    return list
end

-- The row of nested checkouts takes its height from the dock tree, and nothing
-- when there is none. Over all its pages each checkout has one button, which
-- names it and its branch.
local function checkStrip(w, what)
    L.updateStrip(w, {})
    expect(L.stripH .. "/" .. #L.strip.buttons, "0/0", what .. " no checkout, no strip")
    local plain = L.dockTop
    expect(plain, L.titleH + 26, what .. " no checkout, no space")
    for _, long in ipairs({ false, true }) do
        for _, count in ipairs({ 1, 2, 4, 7, 60 }) do
            local label = string.format("%s strip of %d%s", what, count, long and " long" or "")
            local list, h, height = entries(count, long), L.bodyH + 12, nil
            local shown, pages, page = 0, 1, 1
            while page <= pages do
                L.updateStrip(w, list, page)
                local strip = L.strip
                pages, height = strip.pages, height or L.stripH
                local where = string.format("%s page %d/%d", label, page, pages)
                expect(strip.page, page, where)
                expect(L.stripH, height, where .. " keeps the height")
                expect(L.dockTop, plain + L.stripH, where .. " dock top")
                assert(#strip.buttons > 0, where .. " is not empty")
                local controls = {}
                for slot, r in ipairs(strip.buttons) do
                    shown, controls[slot] = shown + 1, r
                    expect(r.index, shown, where .. " next checkout")
                    local ending = long and "-" .. shown or ": main"
                    assert(r.text:sub(1, 5) == list[shown].name:sub(1, 5) and r.text:find(": ", 1, true) and
                        r.text:sub(-#ending) == ending, where .. " names the checkout and its branch: " .. r.text)
                end
                expect(strip.back ~= nil and strip.next ~= nil, pages > 1, where .. " turns only when there is more")
                controls[#controls + 1], controls[#controls + 2] = strip.back, strip.next
                for slot, r in ipairs(controls) do
                    within(r, 0, L.titleH + 22, w, L.stripH, where)
                    holds(r.w, r.text, 0, where)
                    expect(r.h, h, where .. " height")
                    local before = controls[slot - 1]
                    assert(not before or r.y >= before.y + h or (r.y == before.y and r.x > before.x + before.w),
                        where .. " apart")
                end
                page = page + 1
            end
            expect(shown, count, label .. " has a button for each")
            assert(count > 4 or pages == 1, label .. " needs no second page")
            assert(count < 60 or w > 640 * scale or pages > 1, label .. " needs more pages")
            L.updateStrip(w, list, 0)
            expect(L.strip.page, pages, label .. " back from the first page is the last")
            L.updateStrip(w, list, pages + 1)
            expect(L.strip.page, 1, label .. " next from the last page is the first")
        end
    end
    L.updateStrip(w, {})
end

-- Captions are whole while they fit three rows, also in a window as narrow as
-- the text scale allows four of them.
local function checkWholeCaptions(w, what)
    local list = { { name = "fixture_nested", branch = "main" },
        { name = "fixture_second", branch = "topic (origin)" },
        { name = "fixture_third", branch = "main" }, { name = "fixture_fourth", branch = "main" } }
    L.updateStrip(w, list)
    expect(L.strip.pages, 1, what .. " one page")
    for index, entry in ipairs(list) do
        expect(L.strip.buttons[index].text, entry.name .. ": " .. entry.branch, what .. " whole caption")
    end
    L.updateStrip(w, {})
end

-- Window points, at the content scale the text scale follows.
for step = 1, 4 do
    scale = step
    expect(L.refreshMetrics(), step > 1, "metrics at scale " .. step)
    -- The smallest leaf the dock tree allows does not grow with the text. From
    -- scale 3 on it is too short for Save, and at scale 4 for this page too.
    for _, w in ipairs({ 200, 136 }) do
        local d = { x = 206, y = L.dockTop, w = w, h = 384 }
        local where = string.format("scale %d in a %dx384 leaf", step, w)
        L.update(L.tree, d, L.assets, L.log)
        local switch, save = L.checkoutPage(2).switch, L.settings.save
        above(switch.y + switch.h, math.max(d.y + d.h, save.y + save.h),
            where .. " Switch in the leaf, or no lower than Save")
        if step <= 3 then
            checkCheckouts(d, where)
        end
    end
    checkWholeCaptions(320 * step, string.format("scale %d at %d wide", step, 320 * step))
    for _, points in ipairs({ { 1000, 640 }, { 1280, 720 }, { 1920, 1080 }, { 2560, 1440 } }) do
        local w, h = math.floor(points[1] * step / 2), points[2] * step
        local what = string.format("scale %d at %dx%d", step, w, h)
        checkHeader(w, what)
        checkStrip(w, what)
        checkWholeCaptions(w, what)
        for _, treeW in ipairs({ 140, 200, 320 }) do
            for _, logH in ipairs({ 112, 176, 112 * step, 176 * step }) do
                if w - treeW - 148 >= 200 and h - L.dockTop - 6 - logH >= 384 * step then
                    place(w, h, treeW, logH)
                    local where = string.format("%s tree %d log %d", what, treeW, logH)
                    checkTree(L.tree, where)
                    checkDetails(L.details, where)
                    checkSources(L.details, where)
                    checkSettings(L.details, where)
                    checkCheckouts(L.details, where)
                    checkAssets(L.assets, where)
                    checkLog(L.log, where)
                    -- The launch and files panes docked into each other's slot.
                    L.update(L.tree, { x = L.assets.x, y = L.assets.y, w = 136, h = L.assets.h },
                        { x = L.details.x, y = L.details.y, w = L.details.w, h = L.details.h }, L.log)
                    checkDetails(L.details, where .. " docked")
                    checkSettings(L.details, where .. " docked")
                    checkCheckouts(L.details, where .. " docked")
                    checkAssets(L.assets, where .. " docked")
                end
            end
        end
    end
end
print("PASS launcher layout at text scales 1 to 4")
