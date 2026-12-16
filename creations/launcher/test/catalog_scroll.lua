-- Run with LuaJIT from the repository root. Exercise the catalog without a GPU.
package.path = "creations/launcher/scripts/?.lua;" .. package.path
IRText = { Size = { SMALL = 1 }, measure = function() return 4 end }
local x, y, wheel, pressed = 80, 150, 0, false
IRLauncher = { pointer = function() return x, y end }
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

local windows = { {1000, 640}, {1280, 720}, {1555, 857}, {1920, 1080}, {2560, 1440} }
for _, wh in ipairs(windows) do
    local w, h = math.floor(wh[1] / 2), wh[2]
    local left = math.min(200, w - 350)
    local top = h - 56 - math.max(130, math.min(h - 512, 176))
    L.header.w = w
    L.update(
        { x = 0, y = 50, w = left, h = h - 50 },
        { x = left + 6, y = 50, w = w - left - 148, h = top },
        { x = w - 136, y = 50, w = 136, h = top },
        { x = left + 6, y = 56 + top, w = w - left - 6, h = h - 56 - top })
    local d, a = L.details, L.assets
    assert(d.preset.x + d.preset.w < a.x)
    assert(d.targetTop + d.combined.dy + d.combined.h < d.more.y)
    assert(a.preview.x >= a.x and a.preview.x + a.preview.w <= w)
    assert(a.preview.y + a.preview.h + 27 < a.ide.y)
    assert(L.tree.track.y + L.tree.track.h < L.tree.up.y)
end
print("PASS catalog scrolling and panel containment")
