-- Run with LuaJIT from the repository root. The details pane's source rows and
-- listed targets, without a GPU.
package.path = "creations/launcher/scripts/?.lua;" .. package.path
IRText = { Size = { SMALL = 1 }, measureCaption = function(text) return #text * 4, 16 end }
IRLauncher = { setPanelTitle = function() end, shortcut = function() return "" end, formatTime = function() return "now" end,
    preset = function() return "none" end, setFieldBorder = function() end,
    OptionType = { FLAG = 0 }, engineOptions = {}, readProjectText = function() end }
local widgets, nextId = {}, 0
local function make(kind, fields)
    nextId = nextId + 1
    fields.kind = kind
    widgets[nextId] = fields
    return nextId
end
IRGui = {
    makePanel = function() return make("panel", {}) end,
    makeLabel = function(x, y, text) return make("label", { x = x, y = y, text = text }) end,
    makeButton = function(x, y, w, h, text, onClick)
        return make("button", { x = x, y = y, w = w, h = h, text = text, onClick = onClick })
    end,
    makeHitRegion = function() return make("region", {}) end,
    makeTextInput = function() return make("input", {}) end,
    makeDropdown = function() return make("dropdown", {}) end,
    makeCheckbox = function() return make("checkbox", {}) end,
    destroyWidget = function(id) widgets[id] = nil end,
    setLabelText = function() end, setTextInputValue = function() end,
    setCoversBelow = function() end, textInputValue = function() return "" end,
}
package.loaded.project = {
    sources = function() return "" end, suggestions = function() return {} end,
}
package.loaded.options = {
    cached = function() return { target = {}, global = {}, byName = {} }, false end,
    problem = function() end,
}

local L = require("launcher_layout")
local catalog = require("catalog_view")
local details = require("details")

local function manifestTarget(name, tier, source)
    return { name = name, display = name, tier = tier, source = source or {}, presets = {} }
end
local function creation(targets)
    local built = {}
    for index, target in ipairs(targets) do
        built[index] = { name = target.name, display = target.display, built = false,
            packagePath = "" }
    end
    return { dir = "creations/demos/mixed", root = ".claude/worktrees/wt", targets = built,
        manifest = { name = "Mixed", description = "", docs = {}, tags = {}, targets = targets } }
end

local sources = {
    { path = "creations/demos/mixed/main.cpp", note = "Entry" },
    { path = "creations/demos/mixed/scene.lua", note = "Scene" },
}
local mixed = creation({
    manifestTarget("IRShow", "showcase", sources),
    manifestTarget("IRProbe", "fixture"),
    manifestTarget("IRBare", "showcase"),
})

local function show(subject, selected, showFixtures)
    local opened = {}
    local app = {
        settings = { favourites = {}, showFixtures = showFixtures }, editorLabel = "VS Code",
        selectedTarget = selected, assetBrowser = { index = { entries = {} } },
        selected = function() return subject end,
        presetIndex = function() return 1 end, log = function() end,
        openInEditor = function(root, path) opened[#opened + 1] = root .. ":" .. path end,
    }
    widgets = {}
    local pane = details.new(app)
    details.show(app, pane, subject)
    return pane, opened
end

local function texts(kind)
    local found = {}
    for id = 1, nextId do
        local widget = widgets[id]
        if widget and widget.kind == kind and widget.text then
            found[#found + 1] = widget
        end
    end
    return found
end
local function find(kind, text)
    for _, widget in ipairs(texts(kind)) do
        if widget.text == text then return widget end
    end
end
local function listed(pane)
    return table.concat(pane.listed, ",")
end
local function targetsHeading()
    for _, widget in ipairs(texts("label")) do
        if widget.text:find("^Targets") then return widget end
    end
end

local pane, opened = show(mixed, 1, false)
local first = assert(find("button", sources[1].path), "no row for the first source")
local second = assert(find("button", sources[2].path), "no row for the second source")
local note = assert(find("label", "Entry"), "the note is missing")
assert(find("label", "Scene"), "the second note is missing")
assert(note.x >= first.x + first.w, "the note sits beside the path")
assert(first.y >= L.details.targetsY and second.y >= first.y + first.h)
assert(targetsHeading().y >= second.y + second.h, "the target list starts below the rows")
first.onClick()
second.onClick()
assert(table.concat(opened, "|") ==
    ".claude/worktrees/wt:" .. sources[1].path .. "|.claude/worktrees/wt:" .. sources[2].path)
assert(listed(pane) == "1,3", listed(pane))
assert(targetsHeading().text == "Targets   1 / 2", targetsHeading().text)

assert(listed(show(mixed, 1, true)) == "1,2,3")
-- A search that lands on a hidden fixture target keeps it runnable.
assert(listed(show(mixed, 2, false)) == "1,2,3")

pane = show(mixed, 3, false)
assert(not find("button", sources[1].path), "a target with no source has no rows")
assert(targetsHeading().y == L.details.targetsY, "no rows, no gap")
assert(targetsHeading().text == "Targets   2 / 2", targetsHeading().text)

-- An all-fixture creation keeps its targets however it was reached.
local probes = creation({ manifestTarget("IRA", "fixture"), manifestTarget("IRB", "fixture") })
assert(catalog.isFixture(probes) and not catalog.isFixture(mixed))
assert(listed(show(probes, 1, false)) == "1,2")
assert(catalog.defaultTarget(creation({ manifestTarget("IRA", "fixture"),
    manifestTarget("IRB", "example") }), false) == 2)

print("PASS launcher source rows and listed targets")
