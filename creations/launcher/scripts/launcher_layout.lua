-- One horizontal GUI unit spans two device pixels at the launcher resolution.
-- main_lua.cpp's GUI sessions click the centers of these controls.
local L = {
    body = { size = 16 }, title = { size = 24 }, heading = { size = 20 },
    accent = { 109, 232, 209 }, muted = { 165, 186, 207 },
    section = { 139, 195, 250 }, warning = { 255, 198, 112 },
}

local function rect(x, y, w, h)
    return { x = x, y = y, w = w, h = h }
end

L.header = rect(0, 0, 640, 46)
L.header.settings = rect(568, 8, 64, 30)
L.header.update = rect(500, 8, 62, 30)
L.header.banner = { x = 128, y = 15 }
L.header.openLog = rect(420, 8, 74, 30)
L.header.picker = rect(136, 9, 200, 28)
L.header.pickerBesideBanner = rect(272, 9, 140, 28)

function L.columns(width, spec)
    local advance = IRText.measure("M", spec or L.body)
    return math.max(4, math.floor(width / math.max(1, advance)))
end

function L.fit(text, width, spec)
    local columns = L.columns(width, spec)
    if #text <= columns then
        return text
    end
    return text:sub(1, columns - 3) .. "..."
end

function L.update(tree, details, assets, log)
    L.tree = tree
    tree.filter = rect(tree.x + 48, tree.y + 26, tree.w - 56, 28)
    tree.rowTop, tree.rowStep, tree.indent = tree.y + 66, 26, 8
    tree.rows = math.max(1, math.floor((tree.h - 106) / tree.rowStep))
    local footer = tree.y + tree.h - 36
    tree.up = rect(tree.x + 8, footer, 32, 28)
    tree.down = rect(tree.x + 44, footer, 32, 28)
    tree.track = rect(tree.x + tree.w - 12, tree.rowTop, 9, tree.rows * tree.rowStep - 2)
    tree.count = { x = tree.x + 82, y = footer + 6 }

    L.details = details
    local x, y, w, h = details.x + 10, details.y, details.w - 20, details.h
    local right = x + w
    details.left, details.cols = x, L.columns(w)
    details.compact = w < 200
    details.name = { x = x, y = y + 28 }
    details.fav = rect(right - 56, y + 26, 56, 28)
    details.ide = rect(x, y + 79, 66, 25)
    details.folder = rect(x + 69, y + 79, 48, 25)
    details.targetTop, details.targetStep = y + 132, 24
    details.targets = math.max(2, math.floor((h - 258) / 51))
    details.buttonsY = y + h - 40
    details.optionsEnd = y + h - 66
    details.preset = rect(right - math.floor(w / 2), details.targetTop + details.targets * 24 + 4,
        math.floor(w / 2), 24)
    L.settings = {
        title = { x = x, y = y + 28 }, editorLabel = { x = x, y = y + 62 },
        editor = rect(x, y + 86, math.min(200, w), 28),
        favourites = { x = x, y = y + 160 },
        save = rect(x, y + 188, 48, 28), revert = rect(x + 54, y + 188, 56, 28),
        close = rect(x + 116, y + 188, 50, 28),
        roots = { title = { x = x, y = y + 234 }, x = x, top = y + 262, step = 32,
            rows = math.max(1, math.floor((h - 266) / 32)),
            buttonW = 44, buttonH = 28, labelDx = 50,
            more = rect(right - 44, y + 228, 44, 26) },
    }

    if details.compact then
        local third = math.floor((w - 4) / 3)
        L.settings.save = rect(x, y + 188, third, 28)
        L.settings.revert = rect(x + third + 2, y + 188, third, 28)
        L.settings.close = rect(x + 2 * (third + 2), y + 188, third, 28)
    end

    L.assets = assets
    x, y, w, h = assets.x + 6, assets.y, assets.w - 12, assets.h
    assets.left, assets.listWidth = x, w
    assets.tabY, assets.tabStep = y + 26, math.floor((w + 2) / 4)
    assets.tabWidth = assets.tabStep - 2
    assets.rowTop, assets.rowStep = y + 110, 24
    assets.rows = math.max(3, math.floor((h - 360) / 24))
    local bottom = assets.rowTop + assets.rows * assets.rowStep
    assets.count = { x = x, y = bottom + 2 }
    assets.metadataTop = bottom + 22
    local top = bottom + 42
    assets.preview = rect(x, top, w, math.max(40, y + h - top - 70))
    assets.ide = rect(x, y + h - 32, w, 26)

    L.log = log
    x, y, w, h = log.x + 8, log.y, log.w - 16, log.h
    log.result = { x = x, y = y + 28 }
    log.lineTop, log.lineStep, log.cols = y + 54, 20, L.columns(w)
    log.rows = math.max(1, math.floor((h - 92) / log.lineStep))
    footer = y + h - 34
    log.up = rect(x, footer, 34, 26)
    log.down = rect(x + 38, footer, 34, 26)
    log.tail = rect(x + 76, footer, 44, 26)
    log.open = rect(x + w - 68, footer, 68, 26)
end

L.update(rect(0, 50, 200, 488), rect(206, 50, 292, 488),
    rect(504, 50, 136, 488), rect(0, 544, 640, 176))

return L
