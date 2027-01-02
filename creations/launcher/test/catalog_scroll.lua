-- Run with LuaJIT from the repository root. Exercise the catalog without a GPU.
package.path = "creations/launcher/scripts/?.lua;" .. package.path
IRText = { Size = { SMALL = 1 }, measureCaption = function() return 4, 16 end }
local x, y, wheel, pressed = 80, 150, 0, false
IRLauncher = { pointer = function() return x, y end, setPanelTitle = function() end,
    shortcut = function() return "" end }
IRInput = { scrollOffset = function() return 0, wheel end }
local function widget() return 1 end
IRGui = {
    isPressed = function() return pressed end,
    makePanel = widget, makeLabel = widget, makeTextInput = widget,
    makeHitRegion = widget, makeButton = widget, destroyWidget = widget,
    setLabelText = widget, setTextInputValue = widget, setCoversBelow = widget,
}

local L = require("launcher_layout")
local catalog = require("catalog_view")
local project = { manifest = { targets = {
    {name = "IRFirst", display = "First"}, {name = "IRSecond", display = "Other demo"},
} } }
assert(catalog.matchingTarget(project, "irsecond") == 2)
assert(catalog.matchingTarget(project, "Other") == 2)
assert(catalog.matchingTarget(project, "") == nil)

local app = {
    creations = {}, settings = { favourites = {} },
    rootList = function() return { "." } end,
}
for i = 1, 80 do
    app.creations[i] = { dir = "item" .. i, root = "." }
end
local view = catalog.new(app)
local function check(expected)
    catalog.scrollInput(app, view)
    assert(view.scroll == expected, tostring(view.scroll) .. " instead of " .. expected)
end

wheel = -1
check(3)
x = 300
check(3)
x, wheel = 80, 0.25
check(3)
check(2)
wheel = 20
check(0)

pressed = true
x, y = L.tree.track.x, view.thumbY + 8
check(0)
y = 1000
check(#view.rows - L.tree.rows)
assert(view.thumbY + view.thumbH == L.tree.track.y + L.tree.track.h)
y = 80
check(0)

local function tiered(dir, ...)
    local targets = {}
    for index, tier in ipairs({ ... }) do
        targets[index] = { name = "IR" .. dir .. index, display = dir, tier = tier }
    end
    return { dir = dir, root = ".", manifest = { name = dir, description = "", kind = "demo",
        group = "", tags = {}, tier = "", targets = targets } }
end
local hidden = {
    creations = { tiered("probe", "fixture", "fixture"), tiered("shiny", "showcase"),
        tiered("mixed", "example", "fixture"), tiered("plain", "") },
    settings = { favourites = { probe = true } },
    rootList = function() return { "." } end,
}
local labels = {}
IRGui.makeLabel = function(_, _, text)
    labels[#labels + 1] = text
    return 1
end
local tree = catalog.new(hidden)
local function names()
    local found = {}
    for _, row in ipairs(tree.rows) do
        found[#found + 1] = row.kind == "group" and row.name or row.creation.dir
    end
    return table.concat(found, ",")
end
local function redraw(needle, showFixtures)
    hidden.settings.showFixtures, tree.needle, labels = showFixtures, needle, {}
    catalog.rebuild(hidden, tree)
    return names()
end
assert(redraw("", false) == "mixed,plain,shiny", names())
assert(catalog.hiddenCount(hidden) == 1)
local drawn = table.concat(labels, "|") .. "|"
assert(drawn:find("|example+|", 1, true) and drawn:find("|showcase|", 1, true), drawn)
assert(not drawn:find("fixture", 1, true), drawn)
assert(redraw("", true) == "FAVOURITES,probe,mixed,plain,probe,shiny", names())
assert(catalog.hiddenCount(hidden) == 0)
assert(redraw("probe", false) == "FAVOURITES,probe,probe", names())
assert(redraw("fixture", false) == "FAVOURITES,probe,mixed,probe", names())
assert(redraw("example", false) == "mixed", names())

-- A row with no room for the whole tier word takes the short one, and the name
-- is cut only when even that does not fit beside it.
local measure = IRText.measureCaption
IRText.measureCaption = function(text) return #text * 10, 16 end
hidden.creations = { tiered("medium_x", "showcase"), tiered("a_much_longer_name", "example") }
redraw("", false)
drawn = table.concat(labels, "|") .. "|"
assert(drawn:find("|  medium_x|show|", 1, true), drawn)
assert(drawn:find("...|ex|", 1, true), drawn)
IRText.measureCaption = measure

local perf = tiered("benchmark", "fixture")
perf.manifest.group = "perf"
hidden.creations = { perf, tiered("probe", "fixture") }
local defaultRows = redraw("", false)
local hiddenCount = catalog.hiddenCount(hidden)
assert(defaultRows == "perf,benchmark" and hiddenCount == 1,
    ("Fixtures off: rows=%s, hidden=%d"):format(defaultRows, hiddenCount))
drawn = table.concat(labels, "|") .. "|"
assert(drawn:find("|    benchmark|fixture|", 1, true), drawn)
print("PASS Fixtures off: perf,benchmark (fixture), 1 hidden")

local activity = require("log_panel")
local log = activity.new(app)
activity.setResult(log, "CLEAN")
for i = 1, 50 do activity.append(log, tostring(i)) end
log.scroll = 49
IRGui.makeLabel = function(_, _, text) return {text = text} end

local windows = { {1000, 640}, {1280, 720}, {1555, 857}, {1920, 1080}, {2560, 1440} }
for _, wh in ipairs(windows) do
    local w, h = math.floor(wh[1] / 2), wh[2]
    local left = math.min(200, w - 350)
    for _, top in ipairs({384, h - 56 - 176, h - 56 - 112}) do
        L.update(
            { x = 0, y = 50, w = left, h = h - 50 },
            { x = left + 6, y = 50, w = w - left - 148, h = top },
            { x = w - 136, y = 50, w = 136, h = top },
            { x = left + 6, y = 56 + top, w = w - left - 6, h = h - 56 - top })
        activity.reflow(log, app)
        assert(log.result.text == "Last run   CLEAN")
        assert(#log.labels == L.log.rows)
        assert(log.scroll <= math.max(0, log.count - L.log.rows))
        local d, a = L.details, L.assets
        assert(d.preset.x + d.preset.w < a.x)
        assert(d.preset.y + d.preset.h + 60 <= d.optionsEnd)
        assert(d.buttonsY + 28 < d.y + d.h)
        assert(a.rowTop + a.rows * a.rowStep <= a.count.y)
        assert(a.preview.x >= a.x and a.preview.x + a.preview.w <= w)
        assert(a.preview.y + a.preview.h + 27 < a.ide.y)
        assert(L.tree.track.y + L.tree.track.h < L.tree.up.y)
    end
end
print("PASS catalog scrolling and panel containment")
