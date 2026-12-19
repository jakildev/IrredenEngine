local L = require("launcher_layout")
local WidgetList = require("widget_list")

local Project = require("project")
local Details = require("details")
local Scroll = require("scroll")
local M = {}
local SMALL = IRText.Size.SMALL
-- In the order of the layout's tab captions.
local KINDS = { "voxel_set", "prefab", "png", "data", "docs", "scripts", "config", "source" }

local function basename(path)
    return path:match("([^/]+)$") or path
end

local function dimensions(bounds)
    if not bounds then
        return false
    end
    local minX, minY, minZ, maxX, maxY, maxZ = bounds:match(
        "min=([%-0-9]+),([%-0-9]+),([%-0-9]+);max=([%-0-9]+),([%-0-9]+),([%-0-9]+)"
    )
    if not minX then
        return false
    end
    return tonumber(maxX) - tonumber(minX), tonumber(maxY) - tonumber(minY),
        tonumber(maxZ) - tonumber(minZ)
end

local function fitZoom(bounds, rect)
    local x, y, z = dimensions(bounds)
    if not x then return 2 end
    -- Each horizontal trixel spans two pixels. Reserve the projected box
    -- at any yaw, then choose a zoom the viewport can represent exactly.
    local span = math.ceil(math.sqrt(2 * (x * x + y * y)))
    local zoom = 1
    while zoom < 16 and span * zoom * 2 <= rect.w and
        (span + 2 * z) * zoom * 2 <= rect.h do
        zoom = zoom * 2
    end
    return zoom
end

local function add(browser, id)
    browser.widgets[#browser.widgets + 1] = id
    return id
end

local function addPreview(browser, id)
    browser.preview.widgets[#browser.preview.widgets + 1] = id
    return id
end

local function clearWidgets(browser)
    WidgetList.clear(browser.widgets)
end

local function clearPreview(browser)
    local slot = browser.preview
    WidgetList.clear(slot.widgets)
    if slot.image then
        IRGui.destroyWidget(slot.image)
    end
    if slot.drag then
        IRGui.destroyWidget(slot.drag)
    end
    if slot.viewport then
        IRRender.setViewportVisible(slot.viewport, false)
        IRRender.destroyViewport(slot.viewport)
        browser.releasedViewport = slot.viewport
    end
    if slot.entity then
        IREntity.destroyTree(slot.entity)
    end
    browser.preview = { yaw = 0, widgets = {} }
end

local function report(browser, kind, path)
    if not IRTest then
        return
    end
    local slot = browser.preview
    IRTest.report("assetKind", kind or "")
    IRTest.report("assetPath", path or "")
    IRTest.report("assetEntity", slot.entity and tostring(slot.entity.entity or slot.entity) or "")
    IRTest.report("assetViewport", slot.viewport and tostring(slot.viewport) or "")
    IRTest.report("assetImage", slot.image and tostring(slot.image) or "")
    IRTest.report("assetHasEntity", slot.entity and "true" or "false")
    IRTest.report("assetHasViewport", slot.viewport and "true" or "false")
    IRTest.report("entityCount", tostring(IRTest.entityCount()))
end

local function addMetadata(browser, asset)
    local prefix = asset.linked and "Link: " or ""
    local name = L.fitTail(asset.name or basename(asset.path), L.assets.listWidth - L.width(prefix))
    addPreview(browser, IRGui.makeLabel(L.assets.left, L.assets.metadataTop,
        prefix .. name, L.muted, SMALL))
end

local function addNotice(browser, text, color)
    local p = L.assets.preview
    return addPreview(browser, IRGui.makeLabel(p.x, p.y, L.fit(text, p.w), color, SMALL))
end

local function addOversizeNotice(browser)
    local text = L.pick({ "TOO LARGE TO PREVIEW", "TOO LARGE" }, L.assets.preview.w)
    return addNotice(browser, text)
end

local function placeViewport(browser)
    local p = L.assets.preview
    local slot = browser.preview
    IRRender.setViewportRect(slot.viewport, p.x, p.y, p.w, p.h)
    slot.drag = IRGui.makeHitRegion(p.x, p.y, p.w, p.h, {})
    slot.placed = { x = p.x, y = p.y, w = p.w, h = p.h }
    local choices, step, gap = L.zoomChoices(p.w)
    if not slot.manualZoom then
        slot.zoom = fitZoom(slot.bounds, p)
        IRRender.setViewportCamera(slot.viewport, slot.zoom, slot.yaw)
    end
    for index, choice in ipairs(choices) do
        addPreview(browser, IRGui.makeButton(p.x + (index - 1) * step, p.y + p.h + 3, step - gap,
            L.assets.zoomH,
            choice == "Fit" and choice or tostring(choice) .. "X", function()
                slot.manualZoom = choice ~= "Fit"
                slot.zoom = slot.manualZoom and choice or fitZoom(slot.bounds, p)
                IRRender.setViewportCamera(slot.viewport, slot.zoom, slot.yaw)
            end, SMALL))
    end
end

local function makeViewport(browser, entity)
    local p = L.assets.preview
    local slot = browser.preview
    slot.zoom = fitZoom(slot.bounds, p)
    slot.entity = entity
    slot.viewport = IRRender.createViewport({
        x = p.x, y = p.y, width = p.w, height = p.h, zoom = slot.zoom, yaw = slot.yaw,
    })
    IRRender.setViewportSubject(slot.viewport, entity)
    placeViewport(browser)
end

local function drawText(slot)
    for i, id in ipairs(slot.lines) do
        IRGui.setLabelText(id, slot.text[i + slot.offset] or "")
    end
end

local function readText(browser, asset)
    local slot, r = browser.preview, L.assets.preview
    local text = IRLauncher.readProjectText(asset.path)
    if not text then
        addNotice(browser, "No text preview", L.muted)
        return
    end
    local columns = L.columns(r.w-3)
    slot.text, slot.lines, slot.offset = {}, {}, 0
    for line in (text .. "\n"):gmatch("([^\n]*)\n") do
        line = line:gsub("\t", "  "):gsub("%c", ""):gsub("[\128-\255]+", "?")
        local start = 1
        while #line - start + 1 > columns do
            local part = line:sub(start, start+columns-1)
            local space = part:match("^.*()%s")
            local cut = space and space > columns/2 and space or columns
            slot.text[#slot.text+1] = part:sub(1,cut)
            start = start+cut
        end
        slot.text[#slot.text+1] = line:sub(start)
    end
    local n, step = L.assets.lines, L.assets.lineStep
    for i = 1, n do
        slot.lines[i] = IRGui.makeLabel(r.x, r.y+(i-1)*step, "", nil, SMALL)
        addPreview(browser, slot.lines[i])
    end
    slot.limit = math.max(0, #slot.text - n)
    slot.rect = {x=r.x,y=r.y,w=r.w,h=n*step}
    Scroll.frame(slot.widgets, slot.rect)
    drawText(slot)
end

local function preview(browser, asset)
    clearPreview(browser)
    local p = L.assets.preview
    addMetadata(browser, asset)
    if asset.kind == "png" then
        browser.preview.image = IRGui.makeImage(p.x, p.y, p.w, p.h, asset.path)
        if IRTest then
            local released = browser.releasedViewport
            local leaked = released and pcall(IRRender.getViewportSubject, released)
            IRTest.report("assetPngOnly", leaked and "false" or "true")
        end
    elseif asset.kind == "voxel_set" then
        browser.preview.bounds = asset.fields.bounds
        local x, y, z = dimensions(asset.fields.bounds)
        if x and (x > 64 or y > 64 or z > 64) then
            browser.preview.oversize = addOversizeNotice(browser)
            if IRTest then
                IRTest.report("assetOversize", "true")
            end
        else
            local ok, value = pcall(IRAsset.loadVoxelSet, IRLauncher.assetPath(asset.path),
                IRComponent.EntityAnchor.CENTER)
            if ok then
                makeViewport(browser,
                    IREntity.createPreviewEntity(C_LocalTransform.new(vec3.new(0, 0, 0)), value))
            else
                addNotice(browser, "LOAD FAILED")
                browser.app.log("preview failed: " .. tostring(value))
            end
        end
    elseif asset.kind == "prefab" then
        local ok, entity, err = pcall(function()
            Prefab.register("__launcher_preview", IRLauncher.assetPath(asset.path))
            return Prefab.spawn("__launcher_preview", nil)
        end)
        if ok and entity then
            makeViewport(browser, entity)
        else
            addNotice(browser, "LOAD FAILED")
            browser.app.log("preview failed: " .. tostring(ok and err or entity))
        end
    else
        readText(browser, asset)
    end
    browser.selected = asset
    IRGui.setVisible(browser.open, true)
    if IRTest then browser.sequence[#browser.sequence + 1] = asset.kind end
    browser.selectionFrames = 0
    report(browser, asset.kind, asset.path)
end

local function drawRows(browser)
    clearWidgets(browser)
    local a, list, files = L.assets, browser.list, browser.filtered
    Scroll.thumb(list, browser.widgets)
    local w = a.listWidth - (list.track and 12 or 0)
    for i = 1, a.rows do
        local file = files[list.offset+i]
        if not file then break end
        local name = L.fitTail(file.name or basename(file.path), w - 8)
        add(browser, WidgetList.mark("assetRow" .. i - 1, IRGui.makeButton(a.left,
            a.rowTop+(i-1)*a.rowStep, w, a.rowStep-2, name, function() preview(browser, file) end, SMALL)))
    end
    if #files == 0 then
        add(browser, IRGui.makeLabel(a.left, a.rowTop, browser.project and
            L.pick({ "No matching files", "No files" }, w) or
            L.pick({ "Choose a project", "No project" }, w), L.muted, SMALL))
    end
    local range = string.format("%d-%d", #files == 0 and 0 or list.offset+1,
        math.min(#files, list.offset+a.rows))
    IRGui.setLabelText(browser.countLabel, L.pick({
        string.format("%s  %s / %d", a.tabs[browser.kind], range, #files),
        range .. "/" .. #files, range }, a.listWidth))
end

function M.rebuild(browser, keepPreview)
    if not keepPreview then
        clearPreview(browser)
        browser.selected = nil
        IRGui.setVisible(browser.open, false)
    end
    local a = L.assets
    local files = {}
    for _, file in ipairs(browser.files) do
        if file.kind == KINDS[browser.kind] and
            (file.name or file.path):lower():find(browser.query:lower(), 1, true) then
            files[#files+1] = file
        end
    end
    browser.filtered = files
    WidgetList.clear(browser.tracks)
    Scroll.bind(browser.list, browser.tracks, {x=a.left,y=a.rowTop,w=a.listWidth,h=a.rows*a.rowStep}, #files, a.rows)
    drawRows(browser)
    return files
end

function M.new(app)
    local browser = {
        app = app, root = app.assetRoot(), index = IRCatalog.assets({ root = app.assetRoot() }),
        kind = 5, query = "", list = {}, files = {}, tracks = {}, widgets = {}, chrome = {},
        preview = { yaw = 0, widgets = {} }, sequence = {},
    }
    browser.panel = WidgetList.mark("assetsPanel",
        IRGui.makePanel(L.assets.x, L.assets.y, L.assets.w, L.assets.h, "Project files"))
    M.reflow(browser)
    return browser
end

local function buildChrome(browser)
    local a, ids = L.assets, browser.chrome
    WidgetList.title(browser.panel, "Project files", a.w)
    for index, kind in ipairs(KINDS) do
        local x = a.left + ((index-1)%a.tabColumns)*a.tabStep
        local y = a.tabY + math.floor((index-1)/a.tabColumns)*a.tabRowStep
        ids[#ids+1] = WidgetList.mark("assetTab:" .. kind,
            IRGui.makeButton(x, y, a.tabWidth, a.tabH, a.tabs[index], function()
                browser.kind, browser.list.offset = index, 0
                M.rebuild(browser)
            end, SMALL))
    end
    local f = a.filter
    ids[#ids+1] = IRGui.makeLabel(a.left, f.y+6, "Find", L.muted, SMALL)
    browser.filter = IRGui.makeTextInput(f.x, f.y, f.w, f.h, "", 60)
    IRGui.setTextInputValue(browser.filter, browser.query)
    ids[#ids+1] = browser.filter
    browser.countLabel = IRGui.makeLabel(a.count.x, a.count.y, "", L.section, SMALL)
    ids[#ids+1] = browser.countLabel
    local editor = browser.app.editorLabel or "VS Code"
    ids[#ids+1] = IRGui.makeButton(a.ide.x, a.ide.y, a.ide.w, a.ide.h,
        L.pick({ "Open file in " .. editor, "Open file", "Open" }, a.ide.w - 4), function() M.openSelected(browser) end, SMALL)
    browser.open = ids[#ids]
end

function M.select(browser, project, target)
    local editor = browser.app.editorLabel
    if browser.project == project and browser.target == target and browser.editor == editor then return end
    browser.project, browser.target, browser.editor = project, target, editor
    browser.files = project and Project.forTarget(project, target) or {}
    local creation = browser.app.selected()
    if project and creation then
        local cover = Details.thumbnailFor(creation, IRLauncher.preset(), browser.index)
        if cover ~= Details.placeholder then
            local duplicate = false
            for _, file in ipairs(browser.files) do
                if file.path == cover then duplicate = true end
            end
            if not duplicate then
                table.insert(browser.files, 1, {name="Project preview", path=cover, kind="png", fields={}, parts={}})
            end
        end
    end
    browser.query, browser.list.offset, browser.kind = "", 0, 5
    browser.selected = nil
    for _, key in ipairs({"docs", "scripts", "config", "source", "voxel_set", "png", "prefab", "data"}) do
        for _, file in ipairs(browser.files) do
            if file.kind == key then
                for i, kind in ipairs(KINDS) do
                    if kind == key then browser.kind = i end
                end
                M.reflow(browser)
                if key == "docs" or key == "scripts" or key == "config" then preview(browser, file) end
                return
            end
        end
    end
    M.reflow(browser)
end

function M.scrollInput(browser)
    if Scroll.poll(browser.list) then drawRows(browser) end
    if Scroll.poll(browser.preview) then drawText(browser.preview) end
end

function M.reflow(browser)
    local selected = browser.selected
    local slot = browser.preview
    local liveViewport = selected and slot.viewport
    local oversize = slot.oversize ~= nil
    -- Entity counts compare only within one layout.
    browser.firstVoxelCount, browser.selectionFrames = nil, 0
    WidgetList.clear(browser.chrome)
    clearWidgets(browser)
    buildChrome(browser)
    M.rebuild(browser, liveViewport)
    if liveViewport then
        WidgetList.clear(slot.widgets)
        slot.widgets = {}
        if slot.drag then
            IRGui.destroyWidget(slot.drag)
            slot.drag = nil
        end
        slot.oversize = nil
        addMetadata(browser, selected)
        placeViewport(browser)
        if oversize then
            slot.oversize = addOversizeNotice(browser)
        end
    elseif selected then
        preview(browser, selected)
    else
        clearPreview(browser)
    end
end

function M.poll(browser)
    local query = IRGui.textInputValue(browser.filter)
    if query ~= browser.query then
        browser.query, browser.list.offset = query, 0
        M.rebuild(browser)
    end
    local slot = browser.preview
    browser.selectionFrames = (browser.selectionFrames or 0) + 1
    if slot.drag and IRGui.isPressed(slot.drag) then
        local mouseX = IRInput.mouseIsoScreen()
        if slot.lastMouseX then
            slot.yaw = slot.yaw + (mouseX - slot.lastMouseX) * 0.01
            IRRender.setViewportCamera(slot.viewport, slot.zoom, slot.yaw)
        end
        slot.lastMouseX = mouseX
    elseif slot.drag then
        slot.lastMouseX = nil
    end
    if slot.viewport and not slot.oversize and IRRender.viewportSubjectOversize(slot.viewport) then
        slot.oversize = addOversizeNotice(browser)
        IRRender.setViewportVisible(slot.viewport, false)
        if IRTest then
            IRTest.report("assetOversize", "true")
        end
    end
    if IRTest then
        if browser.reportedSequence ~= #browser.sequence then
            IRTest.report("assetSequence", table.concat(browser.sequence, "|"))
            browser.reportedSequence = #browser.sequence
        end
        if slot.entity and browser.selectionFrames >= 2 then
            local count = IRTest.entityCount()
            local drawn = slot.viewport and IRRender.getViewportSubject(slot.viewport)
            IRTest.report("assetSubjectMatches",
                drawn and tostring(drawn) == tostring(slot.entity.entity or slot.entity)
                    and "true" or "false")
            if not browser.firstVoxelCount and #browser.sequence == 1 then
                browser.firstVoxelCount = count
            elseif browser.firstVoxelCount and #browser.sequence >= 3 and
                browser.sequence[#browser.sequence] == "voxel_set" and
                browser.sequence[#browser.sequence - 1] == "png" then
                IRTest.report("assetCountRestored",
                    count == browser.firstVoxelCount and "true" or "false")
            end
        end
    end
end

function M.previewIndex(browser, kindKey, index)
    -- The preview regression fixture explicitly supplies its test library.
    if IRTest and not browser.project then browser.files = browser.index.entries end
    for kindIndex, kind in ipairs(KINDS) do
        if kind == kindKey then
            browser.kind = kindIndex
            local assets = M.rebuild(browser)
            if assets[index] then
                preview(browser, assets[index])
                return true
            end
            return false
        end
    end
    return false
end

function M.openSelected(browser)
    if browser.selected then
        browser.app.openInEditor(browser.app.settings.activeRoot, browser.selected.path)
    end
end

-- Re-indexes for @p root (the active root) and drops the preview, which may
-- hold an asset of the previous root.
function M.setRoot(browser, root)
    browser.root = root
    browser.index = IRCatalog.assets({ root = root })
    browser.files, browser.project, browser.target = {}, nil, nil
    browser.list.offset = 0
    M.rebuild(browser)
    M.report(browser)
end

function M.report(browser)
    if IRTest then
        local paths = {}
        for _, entry in ipairs(browser.index.entries) do
            paths[#paths + 1] = entry.path
        end
        IRTest.report("assetIndex", table.concat(paths, "|"))
    end
end

return M
