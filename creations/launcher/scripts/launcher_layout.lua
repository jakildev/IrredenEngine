-- Leaf-relative geometry for every zone. One horizontal GUI unit spans two
-- device pixels. Text is drawn at the display's text scale while the dock tree
-- is not, so a length that holds text is the run's measured extent plus fixed
-- padding, and a control its leaf has no room for is left out.
local L = {
    stripH = 0,
    body = { size = 16 }, title = { size = 24 }, heading = { size = 20 },
    accent = { 109, 232, 209 }, muted = { 165, 186, 207 },
    section = { 139, 195, 250 }, warning = { 255, 198, 112 },
}

-- The header inset and the chevron reserve of a dropdown, both sides.
local DROPDOWN_INSET = 24
local HINT = "/ Search    B Build    Enter Run"
local STRIP_ROWS = 3
local TAB_CAPTIONS = { "VOX", "PFB", "PNG", "Data", "Docs", "Lua", "Cfg", "Code" }
local SHORT_TAB_CAPTIONS = { "VOX", "PFB", "PNG", "Dat", "Doc", "Lua", "Cfg", "Src" }

local function rect(x, y, w, h)
    return { x = x, y = y, w = w, h = h }
end

-- @p spec is the caption's text spec, nil for `IRText.Size.SMALL`.
function L.width(text, spec)
    return (IRText.measureCaption(text, spec or IRText.Size.SMALL))
end

function L.columns(width, spec)
    return math.max(4, math.floor(width / math.max(1, L.width("M", spec))))
end

-- The longest whole-character cut of @p text that fits @p width with an
-- ellipsis, or nothing when not even the ellipsis fits.
local function elide(text, width, spec, keepTail)
    if L.width(text, spec) <= width then
        return text
    end
    local starts = {}
    for index = 1, #text do
        local byte = text:byte(index)
        if byte < 0x80 or byte >= 0xC0 then
            starts[#starts + 1] = index
        end
    end
    starts[#starts + 1] = #text + 1
    local function cut(count)
        if keepTail then
            return "..." .. text:sub(starts[#starts - count])
        end
        return text:sub(1, starts[count + 1] - 1) .. "..."
    end
    if L.width(cut(0), spec) > width then
        return ""
    end
    local low, high = 0, #starts - 1
    while low < high do
        local middle = math.ceil((low + high) / 2)
        if L.width(cut(middle), spec) <= width then
            low = middle
        else
            high = middle - 1
        end
    end
    return cut(low)
end

function L.fit(text, width, spec)
    return elide(text, width, spec, false)
end

function L.fitTail(text, width, spec)
    return elide(text, width, spec, true)
end

-- The first of @p choices that fits @p width, else the last one elided.
function L.pick(choices, width, spec)
    for _, text in ipairs(choices) do
        if L.width(text, spec) <= width then
            return text
        end
    end
    return L.fit(choices[#choices], width, spec)
end

function L.dropdownItems(items, width, spec)
    local shown = {}
    for index, text in ipairs(items) do
        shown[index] = L.fitTail(text, width - DROPDOWN_INSET, spec)
    end
    return shown
end

-- A track keeps its width, so its thumb drops the grip the text outgrows.
function L.thumbCaption(width)
    return L.width("=") <= width and "=" or ""
end

-- Widths for a row of captions and their paddings. Past @p available the
-- padding shrinks first, then the captions, which the caller elides.
function L.widths(captions, paddings, available)
    local widths, text, padding = {}, 0, 0
    for index, caption in ipairs(captions) do
        widths[index] = L.width(caption)
        text, padding = text + widths[index], padding + paddings[index]
    end
    local slack = math.max(0, math.min(1, (available - text) / padding))
    local scale = math.min(1, available / text)
    for index, width in ipairs(widths) do
        widths[index] = math.max(1, math.floor(width * scale) + math.floor(paddings[index] * slack))
    end
    return widths
end

-- Places @p widths left to right, wrapping a run that passes @p available to a
-- new row. Returns an `{ x, w, row }` per run, rows from 0, and the row count.
function L.flow(widths, available, gap)
    local placed, x, row = {}, 0, 0
    for index, width in ipairs(widths) do
        width = math.min(width, available)
        if x > 0 and x + width > available then
            x, row = 0, row + 1
        end
        placed[index] = { x = x, w = width, row = row }
        x = x + width + gap
    end
    return placed, row + 1
end

-- Takes the line heights text draws at now. True when a metric moved since the
-- last call: the native route goes live after the scripts load, and the text
-- scale follows the display, so every zone then needs a new layout.
function L.refreshMetrics()
    local key = {}
    for _, name in ipairs({ "body", "heading", "title" }) do
        local width, height = IRText.measureCaption("M", L[name])
        L[name .. "H"] = height
        key[#key + 1] = width .. "x" .. height
    end
    local metrics = table.concat(key, "|")
    local changed = metrics ~= L.metrics
    L.metrics = metrics
    L.titleBar = L.bodyH + 8
    L.dockTop = L.titleH + 26 + L.stripH
    return changed
end

-- @p banner is the update row to show, `{ full, short, ready, log }`, or nil;
-- its `widest`, when it has one, is the text the full form is given room for.
-- @p pull offers a source pull in place of the update, and leaves the hint out.
-- @p fixtures is the fixtures button's captions, longest first, or nil for no
-- button. With it the picker gives up width so the hint keeps its place.
function L.updateHeader(width, banner, pull, fixtures)
    local b = L.bodyH
    local header = rect(0, 0, width, L.titleH + 22)
    local function middle(height)
        return math.floor((header.h - height) / 2)
    end
    header.name = { x = 10, y = middle(L.titleH) }
    header.product = { x = header.name.x + L.width("Irreden", L.title) + 8, y = middle(L.headingH) }
    local right = width - 8
    local function button(caption, padding)
        local w = L.width(caption) + padding
        right = right - w
        local r = rect(right, middle(b + 14), w, b + 14)
        right = right - 6
        return r
    end
    header.settings = button("Settings", 32)
    local ready = banner and banner.ready
    header.updateText = pull and "Pull updates" or ready and "Restart" or "Update"
    header.update = button(header.updateText, pull and 46 or ready and 34 or 38)
    header.openLog = banner and banner.log and button("UPDATE LOG", 34) or nil
    local left = header.product.x + L.width("Launcher", L.heading)
    if fixtures then
        -- The banner or the picker keeps room for a few characters.
        local reserve = banner and L.width(banner.short) + 40 or
            DROPDOWN_INSET + L.width("......") + 40
        local caption = L.pick(fixtures, right - left - reserve - 24)
        header.fixtures = button(caption, 24)
        header.fixtures.text = caption
    end
    local controls = (header.fixtures or header.openLog or header.update).x
    if left > controls - 4 then
        left, header.product = header.product.x - 8, nil
    end

    local function picker(x, w, limit)
        w = math.min(w, limit - x - 4)
        return w > DROPDOWN_INSET + L.width("...") and rect(x, middle(b + 12), w, b + 12) or nil
    end
    if banner then
        local x = left + 28
        local room = controls - x - 4
        -- The full text leaves the picker room for a few characters.
        local span = L.width(banner.widest or banner.full)
        local wide = span + DROPDOWN_INSET + L.width("......") + 24 <= room
        local text = wide and banner.full or L.fit(banner.short, room)
        header.banner = { x = x, y = middle(b), text = text, wide = wide }
        header.picker = picker(x + (wide and span or L.width(text)) + (wide and 20 or 34), 140, controls)
    else
        local x, full = left + 36, 160 + L.width("M") * 10
        local hintX = (header.fixtures or header.update).x - 22 - L.width(HINT)
        local beside = hintX - 14 - x
        if fixtures and not pull and beside >= DROPDOWN_INSET + L.width("M") * 10 then
            full = math.min(full, beside)
        end
        header.picker = picker(x, full, controls)
        local taken = header.picker and header.picker.x + header.picker.w or left
        if not pull and hintX >= taken + 14 then
            header.hint = { x = hintX, y = middle(b), text = HINT }
        end
    end
    L.header = header
end

-- Splits @p widths into pages of `STRIP_ROWS` rows whose last row leaves
-- @p reserve free at its end. Returns `L.flow`'s runs with their `page`, and the
-- page count.
local function paginate(widths, available, gap, reserve)
    local placed, x, row, page = {}, 0, 0, 1
    for index, width in ipairs(widths) do
        while x + width > available - (row == STRIP_ROWS - 1 and reserve or 0) and (x > 0 or row > 0) do
            x, row = 0, row + 1
            if row == STRIP_ROWS then
                row, page = 0, page + 1
            end
        end
        placed[index] = { x = x, w = width, row = row, page = page }
        x = x + width + gap
    end
    return placed, page
end

-- The rows under the header with a button for each nested checkout,
-- `{ name, branch }` in @p entries, which move the dock tree down by their
-- height; none for no entry. Captions are whole while they fit three rows. Past
-- that, one too long for its share of the width keeps the start of the name and
-- the end of the branch, and entries that still need more rows are split into
-- pages: `back` and `next` at the end of the third row turn them, round at
-- either end, and @p page is the one to show. A button's `index` is its entry's.
function L.updateStrip(width, entries, page)
    local h, gap, padding = L.bodyH + 12, 4, 20
    local strip = { buttons = {}, page = 1, pages = 1 }
    local available = width - 16
    local least = 20 * L.width("M") + padding
    local perRow = math.max(1, math.min(#entries, math.floor((available + gap) / (least + gap))))
    local widths, placed, rows = {}, {}, 0
    for share = 1, perRow do
        local most = math.floor((available - (share - 1) * gap) / share)
        for index, entry in ipairs(entries) do
            widths[index] = math.min(most, L.width(entry.name .. ": " .. entry.branch) + padding)
        end
        placed, rows = L.flow(widths, available, gap)
        if rows <= STRIP_ROWS then break end
    end
    local function place(x, row, w)
        return rect(8 + x, L.titleH + 22 + row * (h + gap), w, h)
    end
    if rows > STRIP_ROWS then
        local backW, nextW = L.width("<") + padding, L.width("99/99 >") + padding
        rows = STRIP_ROWS
        placed, strip.pages = paginate(widths, available, gap, backW + nextW + 2 * gap)
        strip.page = ((page or 1) - 1) % strip.pages + 1
        strip.next = place(available - nextW, rows - 1, nextW)
        strip.next.text = strip.page .. "/" .. strip.pages .. " >"
        strip.back = place(available - nextW - gap - backW, rows - 1, backW)
        strip.back.text = "<"
    end
    for index, p in ipairs(placed) do
        if (p.page or 1) == strip.page then
            local entry, button = entries[index], place(p.x, p.row, p.w)
            local room = p.w - padding
            button.index, button.text = index, entry.name .. ": " .. entry.branch
            if L.width(button.text) > room then
                local nameW = math.max(math.floor(room * 0.4), room - L.width(": " .. entry.branch))
                local name = L.fit(entry.name, nameW)
                button.text = name .. ": " .. L.fitTail(entry.branch, room - L.width(name .. ": "))
            end
            strip.buttons[#strip.buttons + 1] = button
        end
    end
    L.stripH = #entries > 0 and rows * (h + gap) or 0
    L.dockTop = L.titleH + 26 + L.stripH
    L.strip = strip
end

local function updateTree(tree)
    local b = L.bodyH
    local control = b + 12
    L.tree = tree
    local fieldX = tree.x + 24 + L.width("Search")
    tree.filter = rect(fieldX, tree.y + L.titleBar + 2, tree.x + tree.w - 8 - fieldX, control)
    tree.rowTop, tree.rowStep, tree.indent = tree.filter.y + control + 12, L.headingH + 6, 8
    local footer = tree.y + tree.h - control - 8
    tree.rows = math.max(0, math.floor((footer - 4 - tree.rowTop) / tree.rowStep))
    local widths = L.widths({ "Prev", "Next" }, { 16, 16 }, tree.w - 16)
    tree.up = rect(tree.x + 8, footer, widths[1], control)
    tree.down = rect(tree.up.x + tree.up.w + 4, footer, widths[2], control)
    tree.upText, tree.downText = L.pick({ "Prev", "<" }, widths[1]), L.pick({ "Next", ">" }, widths[2])
    tree.track = rect(tree.x + tree.w - 15, tree.rowTop, 9, tree.rows * tree.rowStep - 2)
    -- A hovered row appends its marker, which must stay clear of the track.
    tree.marker = " <"
    tree.rowTextW = tree.w - 23 - L.width(tree.marker, L.heading)
    local countX = tree.down.x + tree.down.w + 6
    tree.count = { x = countX, y = footer + 6, w = tree.x + tree.w - 4 - countX }
end

local function updateSettings(details)
    local b = L.bodyH
    local x, y, w, right = details.left, details.y, details.w - 20, details.x + details.w - 10
    local control = b + 12
    local titleY = y + L.titleBar + 4
    local labelY = titleY + L.titleH + 10
    local editorY = labelY + b + 8
    local favouritesY = editorY + control + 46
    local buttonY = favouritesY + b + 12
    local widths = { L.width("Save") + 32, L.width("Revert") + 32, L.width("Close") + 30 }
    details.compact = w < widths[1] + widths[2] + widths[3] + 46
    if details.compact then
        local third = math.floor((w - 4) / 3)
        local narrow = third < L.width("Revert")
        for index, caption in ipairs({ "Save", "Revert", "Close" }) do
            widths[index] = narrow and L.width(caption) + 8 or third
        end
    end
    local placed, rows = L.flow(widths, w, details.compact and 2 or 6)
    local function button(index)
        local p = placed[index]
        return rect(x + p.x, buttonY + p.row * (control + 2), p.w, control)
    end
    local rootsY = buttonY + control + 18 + (rows - 1) * (control + 2)
    local top = rootsY + b + 12
    local rootW = L.width("DROP") + 28
    local settings = {
        title = { x = x, y = titleY }, editorLabel = { x = x, y = labelY },
        editor = rect(x, editorY, math.min(128 + 18 * L.width("M"), w), control),
        favourites = { x = x, y = favouritesY },
        save = button(1), revert = button(2), close = button(3),
    }
    settings.roots = {
        title = { x = x, y = rootsY, w = w - rootW - 4 }, x = x, top = top, step = b + 16,
        rows = math.max(1, math.floor((y + details.h - top - 4) / (b + 16))),
        buttonW = rootW, buttonH = control, labelDx = rootW + 6,
        more = rect(right - rootW, rootsY - 6, rootW, b + 10),
    }
    L.settings = settings
end

-- The Settings page for @p count nested checkouts, which has the leaf to
-- itself: `toggle` is the button in the title row that opens it and leads
-- back, and `titleW` what it leaves the title of either page. Under them come
-- a dropdown that picks the checkout when there is more than one, a caption
-- line, the branch rows, up to two remark lines and the buttons. One checkout
-- is shown at a time, so a leaf fits every number of them. In a short leaf the
-- remarks give way to the first rows, and a leaf too narrow for both buttons
-- keeps Switch.
function L.checkoutPage(count)
    local d, s, b = L.details, L.settings, L.bodyH
    local x, w, control = d.left, d.w - 20, b + 12
    if count == 0 then
        return { titleW = w }
    end
    local least = L.width("More")
    local text = L.pick({ "Nested checkouts", "Checkouts", "More" },
        math.max(least, w - L.width("Settings", L.title) - 26))
    local toggleW = math.min(math.max(L.width(text), L.width("Close")) + 20, w)
    local toggle = rect(x + w - toggleW, d.y + L.titleBar + 2, toggleW, control)
    toggle.text = text
    local y = math.max(s.title.y + L.titleH, toggle.y + control)
    local rowStep, line = b + 6, b + 4
    local bottom = d.y + d.h - 6
    local fixed = b + control * (count > 1 and 2 or 1)
    local gap = math.max(4, math.min(8, math.floor((bottom - y - fixed - rowStep) / 5)))
    local room = bottom - y - fixed - gap * (count > 1 and 5 or 4)
    local remarks, rows = 2, 0
    while true do
        rows = math.floor((room - remarks * line) / rowStep)
        if remarks == 0 or rows >= (remarks == 2 and 4 or 1) then break end
        remarks = remarks - 1
    end
    rows = math.max(1, rows)
    y = y + gap
    local picker
    if count > 1 then
        picker = rect(x, y, math.min(128 + 18 * L.width("M"), w), control)
        y = y + control + gap
    end
    local page = {
        toggle = toggle, titleW = toggle.x - x - 6, picker = picker, caption = { x = x, y = y, w = w },
        rows = rows, rowStep = rowStep, remarks = {},
    }
    y = y + b + gap
    page.list = rect(x, y, w, rows * rowStep)
    y = y + page.list.h + gap
    for index = 1, remarks do
        page.remarks[index] = { x = x, y = y }
        y = y + line
    end
    local captions = { "Switch", "Default branch" }
    if L.width(captions[1]) + L.width(captions[2]) + 46 > w then captions[2] = "Default" end
    if L.width(captions[1]) + L.width(captions[2]) + 8 > w then captions[2] = nil end
    local widths = L.widths(captions, { 28, 20 }, w - 6)
    page.switch = rect(x, y, widths[1], control)
    page.switch.text = L.fit(captions[1], widths[1])
    if captions[2] then
        page.default = rect(x + widths[1] + 6, y, widths[2], control)
        page.default.text = captions[2]
    end
    return page
end

local function updateDetails(details)
    local b = L.bodyH
    L.details = details
    local x, y, w, h = details.x + 10, details.y, details.w - 20, details.h
    local right = x + w
    details.left = x
    details.name = { x = x, y = y + L.titleBar + 4 }
    details.empty = { x = x, y = y + L.titleBar + 6 }
    local favW = math.min(w, L.width("Favourite") + 20)
    details.fav = rect(right - favW, y + L.titleBar + 2, favW, b + 12)
    details.descriptionY = math.max(details.name.y + L.titleH + 6,
        details.fav.y + details.fav.h + 4)
    local toolY, toolH = details.descriptionY + b + 5, b + 9
    local tools = L.widths({ "VS Code", "Folder" }, { 38, 24 }, w - 7)
    details.ide = rect(x, toolY, tools[1], toolH)
    details.folder = rect(x + tools[1] + 3, toolY, tools[2], toolH)
    local dirX = details.folder.x + details.folder.w + 4
    details.dir = { x = dirX, y = toolY + 5, w = math.max(0, right - dirX) }
    details.targetsY = toolY + toolH + 6
    details.targetTop, details.targetStep = details.targetsY + b + 6, b + 8
    details.optionStep, details.controlH = b + 12, b + 8
    -- Below the targets: the preset, the option tabs, then the option rows.
    details.tabDy, details.tabH = details.controlH + 5, b + 7
    details.optionsDy = L.optionTabs(false).optionsDy
    local _, _, rows = L.launchButtons(true)
    details.buttonRowStep = b + 14
    details.buttonsY = y + h - b - 24 - (rows - 1) * details.buttonRowStep
    details.statusY = details.buttonsY - b - 6
    details.optionsEnd = details.statusY - 4
    -- The targets and the option rows split what the fixed controls leave.
    details.targets = math.max(1, math.floor(
        (details.optionsEnd - details.targetTop - details.optionsDy) /
        (details.targetStep + details.optionStep - 1)))
    details.preset = rect(right - math.floor(w / 2),
        details.targetTop + details.targets * details.targetStep + 9,
        math.floor(w / 2), details.controlH)
    updateSettings(details)
end

-- The pane with @p count source rows between the tool row and the targets: how
-- many fit (at most three) while one target, the preset and the option tabs
-- still do, their pitch, and where the target list goes below them.
function L.sourceRows(count)
    local d = L.details
    local step = L.bodyH + 10
    local room = d.statusY - d.targetTop - d.targetStep - d.optionsDy - 4
    local rows = math.max(0, math.min(count, 3, math.floor(room / step)))
    local shift = rows * step
    return { rows = rows, top = d.targetsY, step = step, h = L.bodyH + 8,
        targetsY = d.targetsY + shift, targetTop = d.targetTop + shift,
        targets = math.max(1, math.floor((d.optionsEnd - d.targetTop - shift - d.optionsDy) /
            (d.targetStep + d.optionStep - 1))) }
end

-- The option controls right of a target's preset, offsets from the pane's left
-- edge and from the preset's top: both tabs (or the one caption), the search
-- field when its row has room, and Reset.
function L.optionTabs(single)
    local details = L.details
    local w = details.w - 20
    local resetW, findW = L.width("Reset") + 26, L.width("Find") + 8
    local tabs, widths = {}, nil
    if single then
        widths = { math.min(L.width("Engine options") + 25, w - resetW - 3), resetW }
        if widths[1] < L.width("Engine options") then
            widths[1] = L.width("Engine options")
        end
    else
        local full, least = L.width("> Target options") + 10, L.width("> Target")
        tabs.full = w >= 2 * full + findW + resetW + 46
        local tab = tabs.full and full or math.min(least + 19, math.floor((w - resetW - 6) / 2))
        tab = math.max(tab, least)
        widths = { tab, tab, resetW }
    end
    local placed, rows = L.flow(widths, w, 3)
    for _, p in ipairs(placed) do
        p.y = details.tabDy + p.row * (details.tabH + 3)
    end
    tabs.reset = placed[#placed]
    tabs.first, tabs.second = placed[1], not single and placed[2] or nil
    tabs.optionsDy = details.tabDy + rows * (details.tabH + 3) + 5
    if rows == 1 then
        tabs.reset.x = w - resetW
        local last = tabs.second or tabs.first
        local findX = last.x + last.w + 3
        local searchW = w - findX - findW - resetW - 6
        if searchW >= 34 then
            tabs.find = { x = findX, w = findW }
            tabs.search = { x = findX + findW, w = searchW }
        end
    end
    return tabs
end

-- The launch row: captions, their places, and the row count. Run comes last
-- and takes what its row leaves.
function L.launchButtons(package)
    local w, runW = L.details.w - 20, L.width("Run", L.heading)
    local function fill(captions, paddings)
        local widths, total = {}, 0
        for index, text in ipairs(captions) do
            widths[index] = L.width(text) + paddings[index]
            total = total + widths[index] + 3
        end
        return captions, widths, total
    end
    local captions, widths, total = fill({ "Build", "Build + Run", "Package" }, { 20, 22, 22 })
    if w < total + runW + 38 then
        captions, widths, total = fill({ "Build", "Build+Run", "Package" }, { 14, 15, 14 })
    end
    if not package then
        captions[3], widths[3] = nil, nil
    end
    captions[#captions + 1], widths[#widths + 1] = "Run", runW + 4
    local placed, rows = L.flow(widths, w, 3)
    placed[#placed].w = w - placed[#placed].x
    return captions, placed, rows
end

local function updateAssets(assets)
    local b = L.bodyH
    L.assets = assets
    local x, y, w, h = assets.x + 6, assets.y, assets.w - 12, assets.h
    assets.left, assets.listWidth = x, w
    local function columns(captions)
        local widest = 0
        for _, text in ipairs(captions) do
            widest = math.max(widest, L.width(text))
        end
        return math.min(4, math.floor((w + 2) / (widest + 6)))
    end
    assets.tabs, assets.tabColumns = TAB_CAPTIONS, columns(TAB_CAPTIONS)
    if assets.tabColumns < 2 then
        assets.tabs = SHORT_TAB_CAPTIONS
        assets.tabColumns = math.max(1, columns(SHORT_TAB_CAPTIONS))
    end
    assets.tabY, assets.tabStep = y + L.titleBar + 2, math.floor((w + 2) / assets.tabColumns)
    assets.tabWidth, assets.tabH, assets.tabRowStep = assets.tabStep - 2, b + 8, b + 10
    local findW = L.width("Find") + 8
    local filterY = assets.tabY + math.ceil(#assets.tabs / assets.tabColumns) * assets.tabRowStep + 1
    assets.filter = rect(x + findW, filterY, w - findW, b + 9)
    assets.rowTop, assets.rowStep = filterY + b + 15, b + 8
    local labels, controls, imageH = 2 * b + 10, 2 * b + 38, 138
    local function previewH(rows)
        return y + h - assets.rowTop - rows * assets.rowStep - labels - controls
    end
    assets.rows = math.max(3, math.floor((previewH(0) - imageH) / assets.rowStep))
    while assets.rows > 1 and previewH(assets.rows) < 40 do
        assets.rows = assets.rows - 1
    end
    local bottom = assets.rowTop + assets.rows * assets.rowStep
    assets.count = { x = x, y = bottom + 5 }
    assets.metadataTop = bottom + b + 6
    assets.preview = rect(x, bottom + labels, w, math.max(8, previewH(assets.rows)))
    assets.zoomH, assets.lineStep = b + 8, b + 2
    assets.lines = math.max(1, math.floor((assets.preview.h + b + 12) / assets.lineStep))
    assets.ide = rect(x, y + h - b - 16, w, b + 10)
end

-- The zoom buttons a preview @p width wide has room for.
function L.zoomChoices(width)
    for _, choices in ipairs({ { "Fit", 2, 4, 8, 16 }, { "Fit", 4, 16 }, { "Fit", 8 } }) do
        local step = math.floor((width + 2) / #choices)
        local widest = math.max(L.width("Fit"), L.width("16X"))
        if widest < step then
            return choices, step, widest <= step - 2 and 2 or 1
        end
    end
    return { "Fit" }, width, 0
end

local function updateLog(log)
    local b = L.bodyH
    L.log = log
    local x, y, w, h = log.x + 8, log.y, log.w - 16, log.h
    log.left, log.width = x, w
    log.lineStep = b + 4
    local footer, bottom = y + h - b - 18, y + h
    -- Output lines come first: the buttons, then the result, give way to one.
    local withResult, without = y + L.titleBar + b + 14, y + L.titleBar + 7
    local lineH = log.lineStep + 4
    local showFooter = footer - withResult >= lineH
    local showResult = bottom - withResult >= lineH
    log.lineTop = showResult and withResult or without
    log.result = showResult and { x = x, y = y + L.titleBar + 4 } or nil
    log.rows = math.max(0, math.floor(
        ((showFooter and footer or bottom) - 4 - log.lineTop) / log.lineStep))
    log.up, log.down, log.tail, log.open = nil, nil, nil, nil
    if showFooter then
        local widths = L.widths({ "Up", "Down", "Latest", "Open log" }, { 26, 18, 20, 36 }, w - 12)
        log.up = rect(x, footer, widths[1], b + 10)
        log.down = rect(x + widths[1] + 4, footer, widths[2], b + 10)
        log.tail = rect(log.down.x + widths[2] + 4, footer, widths[3], b + 10)
        log.open = rect(x + w - widths[4], footer, widths[4], b + 10)
    end
end

function L.update(tree, details, assets, log)
    updateTree(tree)
    updateDetails(details)
    updateAssets(assets)
    updateLog(log)
end

L.refreshMetrics()
L.updateHeader(640)
L.updateStrip(640, {})
L.update(rect(0, 50, 200, 488), rect(206, 50, 292, 488),
    rect(504, 50, 136, 488), rect(0, 544, 640, 176))

return L
