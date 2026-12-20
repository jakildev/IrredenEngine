local Options = require("options")
local Project = require("project")
local Scroll = require("scroll")
local L = require("launcher_layout")
local WidgetList = require("widget_list")
local catalogView = require("catalog_view")
local settingsModule = require("settings")

local M = {}

local SMALL = IRText.Size.SMALL
-- Absent on purpose: IRGui.makeImage draws its placeholder for a missing in-base file.
M.placeholder = "creations/launcher/missing-thumbnail.png"

local function thumbnailIndex(assetIndex)
    if assetIndex.thumbnailIndex then
        return assetIndex.thumbnailIndex
    end
    local index = { references = {}, screenshots = {} }
    for _, asset in ipairs(assetIndex.entries) do
        if asset.kind == "png" then
            local dir, preset = asset.path:match("^(creations/.+)/test/references/([^/]+)/")
            if dir then
                local key = dir .. "|" .. preset
                if not index.references[key] or asset.path < index.references[key] then
                    index.references[key] = asset.path
                end
            else
                dir = asset.path:match("^(creations/.+)/save_files/screenshots/")
                local current = dir and index.screenshots[dir]
                if dir and (not current or asset.mtime > current.mtime) then
                    index.screenshots[dir] = asset
                end
            end
        end
    end
    assetIndex.thumbnailIndex = index
    return index
end

function M.thumbnailFor(creation, preset, assetIndex)
    if not creation or not creation.manifest then
        return M.placeholder
    end
    if creation.manifest.thumbnail and creation.manifest.thumbnail ~= "" then
        return creation.manifest.thumbnail
    end
    local index = thumbnailIndex(assetIndex)
    local reference = index.references[creation.dir .. "|" .. preset]
    local newestScreenshot = index.screenshots[creation.dir]
    return reference or (newestScreenshot and newestScreenshot.path) or M.placeholder
end

local function clip(text, cols)
    if #text <= cols then
        return text
    end
    return "..." .. text:sub(#text - cols + 4)
end

local function builtText(target)
    if not target.built then
        return "Build on first run"
    end
    if target.rebuildSuggested then
        return "Rebuild suggested"
    end
    return "Built " .. IRLauncher.formatTime(target.mtime)
end

-- The newest archive on disk, which may predate the last Package run: the
-- run's own result is its exit line in the log.
local function packageText(target, cols)
    if target.packagePath == "" then
        return "NO PACKAGE YET"
    end
    local prefix = "LATEST "
    return prefix .. clip(target.packagePath, cols - #prefix)
end

local function verdictText(target)
    local run = target.lastRun
    if not run then
        return "No runs yet"
    end
    local monthDay, minute = (run.at or ""):match("^%d+%-(%d+%-%d+)T(%d+:%d+)")
    return "Last " .. run.verdict .. (monthDay and (" " .. monthDay .. " " .. minute) or "")
end

function M.new()
    return { widgets = {}, rows = {}, fields = {}, tracks = {}, models = {}, list = {}, options = {},
        panel = IRGui.makePanel(L.details.x, L.details.y, L.details.w, L.details.h, "Launch") }
end

local function add(ids, id)
    ids[#ids+1] = id
    return id
end

local function label(ids, x, y, text, width, color, font)
    return add(ids, IRGui.makeLabel(x, y, L.fit(text, width, font or SMALL), color, font or SMALL))
end

local invalid = {255, 127, 118}
local function mark(field)
    local opt = field.opt
    local color
    if Options.validate(opt) then
        color = invalid
    elseif opt.value ~= "" and (opt.value or opt.original) then
        color = L.accent
    end
    IRLauncher.setFieldBorder(field.custom or field.id, color)
end

local function sync(d)
    local redraw, edited = false, nil
    for _, field in ipairs(d.inputs or {}) do
        local opt, id = field.opt, field.id
        local before, selected = opt.value, opt.selected
        if opt.kind == "flag" then
            opt.value = IRGui.checkboxState(id)
        elseif opt.items then
            if field.custom and opt.selected == opt.customIndex then
                opt.value = IRGui.textInputValue(field.custom)
            end
            if Options.select(opt, IRGui.dropdownSelected(id)) then redraw = true end
        else
            opt.value = IRGui.textInputValue(id)
        end
        if before ~= opt.value or selected ~= opt.selected then
            edited = opt
            mark(field)
        end
    end
    if edited then
        local reason = Options.validate(edited)
        if reason then
            d.problem, d.problemGlobal = edited.name .. "   " .. reason, d.global
        else
            d.problem, d.problemGlobal = Options.problem(d.model)
        end
        if Options.save(d.model) == false then d.log("Could not save launch options") end
    end
    return redraw
end

function M.clear(d)
    sync(d)
    d.loadingLabel = nil
    d.inputs, d.dropdown, d.model, d.search = {}, nil, nil, nil
    WidgetList.clear(d.tracks)
    WidgetList.clear(d.fields)
    WidgetList.clear(d.rows)
    WidgetList.clear(d.widgets)
end

local function drawTargets(app, d)
    WidgetList.clear(d.rows)
    local r = d.list.rect
    Scroll.thumb(d.list, d.rows)
    local w = r.w - (d.list.track and 12 or 0)
    local targets = app.selected().targets
    for slot = 1, d.visible do
        local index = slot + d.list.offset
        local target = targets[index]
        local y = r.y + (slot-1)*24
        local selected = index == app.selectedTarget
        local title = target.display ~= "" and target.display or target.name
        local status = target.rebuildSuggested and "Rebuild" or (target.built and "Built" or "Unbuilt")
        local statusWidth = target.rebuildSuggested and 68 or 50
        label(d.rows, r.x, y+3, (selected and "> " or "  ") .. title, w-statusWidth-5,
            selected and L.accent or nil, L.body)
        label(d.rows, r.x+w-statusWidth, y+4, status, statusWidth,
            target.built and not target.rebuildSuggested and L.muted or L.warning)
        add(d.rows, IRGui.makeHitRegion(r.x, y, w, 23, { onClick = function()
            app.selectTarget(index)
            app.refreshDetails()
        end }))
    end
end

local function filterOptions(d)
    local l = L.details
    local needle = (d.query or ""):lower():gsub("^%-%-", ""):gsub("-", " ")
    d.group = {}
    for _, opt in ipairs(d.global and d.model.global or d.model.target) do
        if opt.label:lower():find(needle, 1, true) or
            opt.name:sub(3):gsub("-", " "):find(needle, 1, true) then
            d.group[#d.group+1] = opt
        end
    end
    WidgetList.clear(d.tracks)
    Scroll.bind(d.options, d.tracks,
        {x=l.left,y=d.top,w=l.w-20,h=math.max(1, math.min(#d.group, d.capacity))*28}, #d.group, d.capacity)
end

local function drawOptions(d)
    sync(d)
    WidgetList.clear(d.fields)
    d.inputs = {}
    Scroll.thumb(d.options, d.fields)
    local r = d.options.rect
    local width = r.w - (d.options.track and 12 or 0)
    if #d.group == 0 then label(d.fields, r.x, r.y, "No matching options", width, L.muted) end
    local control = math.floor(width * 0.55)
    for row = 1, d.capacity do
        local opt = d.group[row + d.options.offset]
        if not opt then break end
        local y = r.y + (row-1)*28
        local x = r.x + width - control
        label(d.fields, r.x, y+4, opt.label, width-control-4, L.muted)
        local id, custom
        if opt.kind == "flag" then
            id = IRGui.makeCheckbox(x, y, control, 24, "Enabled", opt.value, SMALL)
        elseif opt.items then
            local menu = control
            if opt.selected == opt.customIndex then
                menu = math.min(72, math.floor(control * 0.48))
                custom = add(d.fields, IRGui.makeTextInput(x+menu+3, y, control-menu-3, 24, "", 256))
                IRGui.setTextInputValue(custom, opt.value)
            end
            id = IRGui.makeDropdown(x, y, menu, 24, opt.items, opt.selected, 24, SMALL)
        else
            id = IRGui.makeTextInput(x, y, control, 24, "", 256)
            IRGui.setTextInputValue(id, opt.value)
        end
        local field = {opt=opt, id=add(d.fields, id), custom=custom}
        d.inputs[#d.inputs+1] = field
        mark(field)
    end
end

local function controls(app, d, creation)
    local l, ids, index = L.details, d.widgets, app.selectedTarget
    local x, w, y = l.left, l.w-20, l.buttonsY
    local target = creation.targets[index]
    local manifest = creation.manifest.targets[index]
    local function button(left, top, width, text, fn)
        add(ids, IRGui.makeButton(left, top, width, 28, text, fn, SMALL))
    end
    local buildW, bothW, packageW = 40, 66, 50
    if w < 218 then buildW, bothW, packageW = 34, 51, 42 end
    button(x, y, buildW, "Build", function() app.build(creation, target.name) end)
    button(x+buildW+3, y, bothW, w < 218 and "Build+Run" or "Build + Run", function() app.run(index, true) end)
    local left = x+buildW+bothW+6
    if manifest.package then
        button(left, y, packageW, "Package", function() app.package(creation, target.name) end)
        left = left + packageW + 3
    end
    add(ids, IRGui.makeButton(left, y, x+w-left, 28, "Run", function() app.run(index) end, L.heading))
    local status = builtText(target) .. "   " .. verdictText(target)
    if not target.rebuildSuggested and manifest.package and target.packagePath ~= "" then
        status = packageText(target, l.cols)
    end
    d.lastStatus = nil
    d.statusText = L.fit(status, w, SMALL)
    d.status = label(ids, x, y-22, d.problem and "" or status, w, L.muted)
    d.errorLabel = label(ids, x, y-22, "", w, invalid)
    if IRTest then
        IRTest.report("packageControls", manifest.package and "1" or "0")
        IRTest.report("packagePaths", manifest.package and (target.name .. "=" .. target.packagePath) or "")
    end
end

function M.show(app, d, creation)
    M.clear(d)
    local l, ids = L.details, d.widgets
    local x, y, w = l.left, l.y, l.w-20
    d.placed = { x = x, y = l.name.y, w = 0, h = 0 }
    if not creation then
        if app.loading then
            d.loadingLabel = label(ids, x, y+30, "Loading projects...", w, L.accent, L.heading)
            label(ids, x, y+61, "Looking for editors, demos and launch targets", w, L.muted)
        else
            label(ids, x, y+30, "Choose a creation", w, L.section, L.heading)
        end
        return
    end
    label(ids, x, y+28, catalogView.displayName(creation), w-60, nil, L.title)
    local f = l.fav
    add(ids, IRGui.makeButton(f.x, f.y, f.w, f.h, app.settings.favourites[creation.dir]
        and "Unpin" or "Favourite", function() app.toggleFavourite(creation.dir) end, SMALL))
    local m = creation.manifest
    local description = m and m.description or (creation.error and creation.error.message or "No creation.json")
    label(ids, x, y+58, description, w, L.muted)
    local project = creation.project
    local target = creation.targets[app.selectedTarget]
    local dir = project and target and project.locations[target.name] or creation.dir
    local a, b = l.ide, l.folder
    add(ids, IRGui.makeButton(a.x, a.y, a.w, a.h, app.editorLabel,
        function() app.openInEditor(creation.root, creation.dir) end, SMALL))
    add(ids, IRGui.makeButton(b.x, b.y, b.w, b.h, "Folder",
        function() app.openFolder(creation.root, dir) end, SMALL))
    label(ids, x+121, y+84, clip(dir, L.columns(w-121, SMALL)), w-121, L.muted)
    if IRTest then
        IRTest.report("detailsRoot", creation.root)
        IRTest.report("detailsDocs", m and table.concat(m.docs, "|") or "")
        IRTest.report("thumbnail", M.thumbnailFor(creation, IRLauncher.preset(), app.assetBrowser.index))
    end
    if not target or not m then return end
    local total = #creation.targets
    d.visible = math.min(total, l.targets)
    local key = settingsModule.presetKey(creation, target.name)
    if d.key ~= key or d.reveal then
        local previous = d.list.offset
        d.list.offset = math.max(0, math.min(app.selectedTarget-1, total-d.visible))
        if d.key and d.key ~= key and d.lastDir == creation.dir and not d.reveal then
            d.list.offset = math.max(app.selectedTarget-d.visible, math.min(previous or 0, app.selectedTarget-1))
        end
        d.options.offset, d.global, d.reveal, d.query = 0, false, false, ""
    end
    d.key, d.lastDir = key, creation.dir
    label(ids, x, y+110, "Targets   " .. app.selectedTarget .. " / " .. total, w, L.section)
    Scroll.bind(d.list, ids, {x=x, y=l.targetTop, w=w, h=d.visible*24}, total, d.visible)
    drawTargets(app, d)
    local presets = m.targets[app.selectedTarget].presets
    local names = {}
    for i, preset in ipairs(presets) do names[i] = preset.name end
    d.preset = app.presetIndex(key, #names)
    local py = l.targetTop + d.visible*24+9
    label(ids, x, py+3, total == 1 and "Preset" or target.display, l.preset.x-x-4, L.accent, L.body)
    if #names > 0 then
        d.dropdown = add(ids, IRGui.makeDropdown(l.preset.x, py, l.preset.w, 24, names, d.preset, 24, SMALL))
    end
    local preset = presets[d.preset]
    local modelKey = (creation.root or ".") .. "|" .. key .. "|" .. (preset and preset.name or "")
    local model, built = Options.cached(d.models, modelKey, target, function()
        local source = Project.sources(project, target.name, creation.dir)
        local suggestions = Project.suggestions(project, target.name, creation.dir)
        return Options.new(source, preset and preset.args or {},
            suggestions, presets, app.optionStore, modelKey, target.launchOptions)
    end)
    if built and model.optionSource ~= "descriptor" then
        app.log(target.name .. ": launch options from source scan (descriptor "
            .. model.optionSource:sub(6) .. ")")
    end
    d.log, d.model = app.log, model
    d.problem, d.problemGlobal = Options.problem(d.model)
    local count = #d.model.target
    d.global = d.global or count == 0
    local function tab(left, width, title, active, fn)
        add(ids, IRGui.makeButton(left, py+29, width, 23, (active and "> " or "") .. title, fn, SMALL))
    end
    local function choose(global)
        d.options.offset, d.global, d.query = 0, global, ""
        M.show(app, d, creation)
    end
    local nextX = x + 84
    if count > 0 then
        local full = w >= 264
        local size = full and 74 or 51
        tab(x, size, full and "Target options" or "Target", not d.global, function() choose(false) end)
        tab(x+size+3, size, full and "Engine options" or "Engine", d.global, function() choose(true) end)
        nextX = x + 2*size + 6
    else
        label(ids, x, py+33, "Engine options", 81, L.section)
    end
    tab(x+w-46, 46, "Reset", false, function()
        M.clear(d)
        if app.optionStore and IRSave.remove(app.optionStore, modelKey) and not IRSave.save(app.optionStore) then
            app.log("Could not reset saved launch options")
        end
        d.models[modelKey] = nil
        choose(d.global)
    end)
    d.top = py+60
    local searchW = x+w-nextX-76
    if searchW >= 34 then
        label(ids, nextX, py+33, "Find", 24, L.muted)
        d.search = add(ids, IRGui.makeTextInput(nextX+24, py+29, searchW, 23, d.query or "", 60))
    else
        d.query = ""
    end
    d.capacity = math.max(1, math.floor((l.optionsEnd-d.top)/28))
    filterOptions(d)
    drawOptions(d)
    controls(app, d, creation)
end

function M.pollPresets(app, d)
    if not d.model then return end
    if sync(d) then drawOptions(d) end
    if d.search then
        local query = IRGui.textInputValue(d.search)
        if d.query ~= query then
            d.query, d.options.offset = query, 0
            filterOptions(d)
            drawOptions(d)
        end
    end
    local x, y = IRLauncher.pointer()
    local r = d.options.rect
    local status, problem, global = d.statusText, d.problem, d.problemGlobal
    if x >= r.x and x < r.x+r.w and y >= r.y and y < r.y+r.h then
        local opt = d.group[d.options.offset+1+math.floor((y-r.y)/28)]
        if opt then
            local hint = opt.help or (opt.kind == "optionalInt" and "Frame count or auto" or opt.kind)
            status = L.fit(opt.name .. "   " .. hint, r.w, SMALL)
            if problem then
                local reason = Options.validate(opt)
                if reason then problem, global = opt.name .. "   " .. reason, d.global end
            end
        end
    end
    if problem then
        local prefix = global ~= d.global and (global and "Engine   " or "Target   ") or ""
        status = L.fit(prefix .. problem, L.details.w-20, SMALL)
    end
    if status ~= d.lastStatus or problem ~= d.lastProblem then
        IRGui.setLabelText(d.status, problem and "" or status)
        IRGui.setLabelText(d.errorLabel, problem and status or "")
        d.lastStatus, d.lastProblem = status, problem
    end
    if d.dropdown then
        local index = IRGui.dropdownSelected(d.dropdown)
        if index > 0 and index ~= d.preset then
            app.setPresetIndex(d.key, index)
            d.options.offset = 0
            app.refreshDetails()
        end
    end
end

function M.scrollInput(app, d)
    if not d.model then return end
    if d.dropdown and IRGui.isDropdownOpen(d.dropdown) then return end
    for _, field in ipairs(d.inputs) do
        if field.opt.items and IRGui.isDropdownOpen(field.id) then return end
    end
    if Scroll.poll(d.list) then drawTargets(app, d) end
    if Scroll.poll(d.options) then drawOptions(d) end
end

function M.revealProblem(app, d)
    if not d.model then return end
    local problem, global, index = Options.problem(d.model)
    if not problem then return end
    d.global, d.query, d.options.offset = global, "", index-1
    M.show(app, d, app.selected())
end

function M.arguments(d)
    if not d.model then return nil, "Select a launch target" end
    sync(d)
    return Options.argv(d.model, IRLauncher.childWindowMode())
end

M.reflow = function(app, d) M.show(app, d, app.selected()) end
return M
