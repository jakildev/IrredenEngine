-- IRLauncher: browse, build and run the creations of the checkout this
-- launcher was built from and of the worktrees configured beside it. The
-- catalog comes from IRCatalog, Build and Package are the `ir-build` tool run
-- through IREngine.spawnTool and polled into the log from a RENDER-phase
-- system, and Run hands the process off to the target through
-- IREngine.handOff from an INPUT-phase system, after a Build when the target
-- is not built yet. Only one child runs at a time, and every creation action
-- first makes that creation's root the active root, so it runs in that
-- checkout and its build tree.

package.path = "scripts/?.lua;" .. package.path

local L = require("launcher_layout")
local catalogView = require("catalog_view")
local details = require("details")
local Project = require("project")
local logPanel = require("log_panel")
local settingsModule = require("settings")
local assetsModule = require("assets")
local updateStatus = require("update_status")
local checkouts = require("checkouts")
local WidgetList = require("widget_list")

local SMALL = IRText.Size.SMALL
local SETTINGS_STORE = IRLauncher.scripted() and "launcher_scripted" or "launcher"
local LOG_FILE = "save_files/launcher.log"
local BASE_ROOT = settingsModule.BASE_ROOT
local CATALOG_ROOT = IRLauncher.catalogRoot()
local SCRIPTED_NOW = 1798761600

local app = {
    creations = {},
    byDir = {},
    selectedDir = nil,
    selectedTarget = 1,
    tool = nil,
    pendingRun = nil,
    launches = 0,
    -- A `--catalog-root` fixture is a read-only catalog source: its rows run
    -- as the base root and it never joins the root list.
    fixtureCatalog = CATALOG_ROOT ~= ".",
}
local SESSION = tostring(app)

function app.discover()
    if app.fixtureCatalog then
        return { BASE_ROOT }
    end
    local ok, roots = pcall(IRCatalog.roots)
    return ok and roots or { BASE_ROOT }
end

app.discoveredRoots = app.discover()
app.settings = settingsModule.new(SETTINGS_STORE)
-- A scripted capture run starts from empty settings, so no earlier run's
-- favourites, folds or roots move the rows it clicks or the screen it captures.
-- `layout_reopen` reads the store the `layout_close` run before it left.
if IRLauncher.scripted() and IRLauncher.session() ~= "layout_reopen" then
    IRSave.clear(SETTINGS_STORE)
    IRSave.save(SETTINGS_STORE)
end
settingsModule.load(app.settings, app.discoveredRoots)
if not IRLauncher.scripted() and not app.fixtureCatalog then
    app.optionStore = "launcher_options"
    IRSave.load(app.optionStore)
end

-- The configured roots in id order, the base first.
function app.rootList()
    if app.fixtureCatalog then
        return { BASE_ROOT }
    end
    return settingsModule.rootList(app.settings)
end

function app.assetRoot()
    return app.fixtureCatalog and CATALOG_ROOT or app.settings.activeRoot
end

app.logView = logPanel.new(app)

function app.log(line)
    logPanel.append(app.logView, line)
    if IRTest then
        IRTest.report("log", logPanel.text(app.logView))
    end
end

app.tree = catalogView.new(app)
app.tree.collapsed = app.settings.collapsed
app.details = details.new(app)
app.updateStatus = updateStatus.new(IRLauncher.updateFailedLog())
app.checkouts = checkouts.new()
app.assetBrowser = assetsModule.new(app)

local fraction = function(value, minPx, maxPx)
    return { mode = IRLayout.SizeMode.FRACTION, value = value, minPx = minPx, maxPx = maxPx }
end
local fixed = function(value, minPx, maxPx)
    return { mode = IRLayout.SizeMode.FIXED_PX, value = value, minPx = minPx, maxPx = maxPx }
end
local root = IRLayout.makeRow(nil, fraction(1), "launcher")
IRLayout.makeLeaf(root, fixed(200, 140, 320), app.tree.panel, "catalog")
local right = IRLayout.makeColumn(root, fraction(1, 344), "right")
local top = IRLayout.makeRow(right, fraction(1, 384), "top")
IRLayout.makeLeaf(top, fraction(1, 200), app.details.panel, "details")
IRLayout.makeLeaf(top, fixed(136, 110, 240), app.assetBrowser.panel, "assets")
local activity = IRLayout.makeLeaf(right, fixed(176, 112), app.logView.panel, "log")
IRLayout.buildSplitters()
IRLayout.setRoot(root, 0, L.dockTop, 640, 720 - L.dockTop)
if app.settings.layout ~= "" then
    IRLayout.deserialize(app.settings.layout)
end
app.layoutRevision = IRLayout.revision()
app.layoutWidths = {}
app.defaultLayout = nil

function app.selected()
    return app.selectedDir and app.byDir[app.selectedDir] or nil
end

function app.refreshDetails()
    app.editorLabel = settingsModule.effectiveEditor(app.settings) == "cursor" and "Cursor" or "VS Code"
    local creation = app.selected()
    local target = creation and creation.targets[app.selectedTarget]
    if target and creation.manifest then
        local project = Project.load(creation, app.assetBrowser.index, app.log)
        assetsModule.select(app.assetBrowser, project, target.name)
    else
        assetsModule.select(app.assetBrowser)
    end
    if app.settings.open then
        return
    end
    details.show(app, app.details, app.selected())
end

function app.rescan()
    if app.loading then return end
    local ok, result
    if app.fixtureCatalog then
        ok, result = pcall(IRCatalog.scan, { root = CATALOG_ROOT, buildDir = "build" })
    else
        ok, result = pcall(IRCatalog.scanRoots, { roots = app.rootList() })
    end
    if not ok then
        app.log("catalog scan failed: " .. tostring(result))
        return
    end
    app.applyCatalog(result)
end

function app.applyCatalog(result)
    app.creations, app.byDir = {}, {}
    -- CMake dispatchers are containers. Keep incomplete leaf projects
    -- and broken manifests visible so their owners can repair them.
    local parents = {}
    for _, item in ipairs(result.creations) do
        if item.manifest then
            local parent = item.dir:match("(.+)/")
            while parent do
                parents[parent] = true
                parent = parent:match("(.+)/")
            end
        end
    end
    for index = 1, #result.creations do
        local creation = result.creations[index]
        if app.fixtureCatalog then
            creation.root = BASE_ROOT
        end
        if creation.manifest or creation.error or not parents[creation.dir] then
            app.creations[#app.creations + 1] = creation
            app.byDir[creation.dir] = creation
        end
    end
    settingsModule.migrateLegacyPresets(app.settings, app.creations)
    if IRTest then
        local lastRuns, rebuilds = {}, {}
        for _, creation in ipairs(app.creations) do
            for _, target in ipairs(creation.targets) do
                lastRuns[#lastRuns + 1] = creation.root .. ":" .. target.name .. "=" ..
                    (target.lastRun and target.lastRun.exe or "-")
                rebuilds[#rebuilds + 1] = target.name .. "=" .. tostring(target.rebuildSuggested)
            end
        end
        IRTest.report("rebuilds", table.concat(rebuilds, "|"))
        IRTest.report("lastRuns", table.concat(lastRuns, "|"))
    end
    if app.selectedDir and not app.byDir[app.selectedDir] then
        app.selectedDir = nil
    end
    app.refreshHeader()
    catalogView.rebuild(app, app.tree)
    app.refreshDetails()
end

-- Header worktree picker: the configured roots, present only while there are
-- two or more of them.
local picker = { widgets = {}, roots = {}, selected = 0 }

function app.refreshPicker()
    WidgetList.clear(picker.widgets)
    picker.id = nil
    picker.roots = app.rootList()
    if #picker.roots >= 2 then
        picker.selected = 1
        for index, root in ipairs(picker.roots) do
            if root == app.settings.activeRoot then
                picker.selected = index
            end
        end
        local hp = L.header.picker
        if hp then
            picker.id = WidgetList.mark("picker", IRGui.makeDropdown(hp.x, hp.y, hp.w, hp.h,
                L.dropdownItems(picker.roots, hp.w), picker.selected, hp.h, SMALL))
            picker.widgets[1] = picker.id
        end
    end
    if IRTest then
        IRTest.report("picker", picker.id and table.concat(picker.roots, "|") or "none")
    end
end

function app.reportRoots()
    settingsModule.report(app.settings)
    if IRTest then
        IRTest.report("discoveredRoots", table.concat(app.discoveredRoots, "|"))
    end
end

-- Makes @p root the active root before process work in it. IRLauncher.selectRoot
-- re-checks the id against fresh discovery and refuses while a tool runs, so
-- a root that vanished, or a busy slot, launches nothing.
function app.confirmRoot(root, what)
    local refusal = IRLauncher.selectRoot(root)
    if refusal then
        app.log(what .. ": root " .. root .. " is unavailable: " .. refusal)
        return false
    end
    if app.settings.activeRoot ~= root then
        app.settings.activeRoot = root
        if not app.fixtureCatalog then
            assetsModule.setRoot(app.assetBrowser, app.assetRoot())
        end
        app.refreshPicker()
        app.reportRoots()
    end
    return true
end

-- The picker's switch: no restart, no rescan; the selection and an open
-- settings panel close, since they may belong to the previous root.
function app.switchRoot(root)
    if app.confirmRoot(root, "ROOT") then
        app.selectedDir = nil
        if app.settings.open then
            settingsModule.close(app.settings)
        end
        catalogView.rebuild(app, app.tree)
        app.refreshDetails()
        app.log("ROOT " .. root .. " active")
        if IRTest then
            IRTest.report("sessionAtSwitch", SESSION)
        end
    else
        app.refreshPicker()
    end
end

function app.toggleRoot(root)
    if root == BASE_ROOT then
        return
    end
    if app.settings.roots[root] then
        if app.settings.activeRoot == root and not app.confirmRoot(BASE_ROOT, "DROP " .. root) then
            return
        end
        app.settings.roots[root] = nil
    else
        app.settings.roots[root] = true
    end
    app.selectedDir = nil
    app.rescan()
    app.refreshPicker()
    settingsModule.show(app, app.settings)
    app.reportRoots()
end

local function rememberTarget()
    local creation = app.selected()
    local target = creation and creation.targets[app.selectedTarget]
    if not target or not app.optionStore then return end
    IRSave.set(app.optionStore, "last|" .. creation.root, {creation.dir, target.name})
    if not IRSave.save(app.optionStore) then app.log("Could not remember selected target") end
end

function app.select(dir)
    local creation = app.byDir[dir]
    if creation and not app.confirmRoot(creation.root, "SELECT " .. dir) then
        return
    end
    local match = creation and catalogView.matchingTarget(creation, app.tree.needle)
    if app.selectedDir ~= dir or match then
        app.selectedDir = dir
        app.selectedTarget = match or
            creation and catalogView.defaultTarget(creation, app.settings.showFixtures) or 1
        app.details.reveal = true
        rememberTarget()
    end
    catalogView.rebuild(app, app.tree)
    app.refreshDetails()
end

function app.selectTarget(index)
    app.selectedTarget = index
    rememberTarget()
end

function app.presetIndex(presetKey, count)
    local stored = app.settings.presets[presetKey]
    if stored and stored >= 1 and stored <= count then
        return stored
    end
    return 1
end

function app.setPresetIndex(presetKey, index)
    app.settings.presets[presetKey] = index
    if app.optionStore and not settingsModule.savePresets(app.settings) then
        app.log("Could not save launch preset")
    end
    settingsModule.report(app.settings)
end

function app.toggleFixtures()
    app.settings.showFixtures = not app.settings.showFixtures
    if not settingsModule.saveShowFixtures(app.settings) then
        app.log("Could not save the fixtures filter")
    end
    -- A fixture target of a mixed creation does not stay selected once hidden.
    local creation = app.selected()
    local target = creation and creation.manifest and creation.manifest.targets[app.selectedTarget]
    if target and target.tier == "fixture" and not app.settings.showFixtures then
        app.selectedTarget = catalogView.defaultTarget(creation, false)
    end
    app.refreshHeader()
    catalogView.rebuild(app, app.tree)
    app.refreshDetails()
end

function app.toggleFavourite(dir)
    app.settings.favourites[dir] = not app.settings.favourites[dir] or nil
    settingsModule.report(app.settings)
    catalogView.rebuild(app, app.tree)
    app.refreshDetails()
end

-- One child at a time: a live tool run, or a hand-off waiting for one.
local function busy(what)
    if app.tool then
        app.log(what .. ": " .. app.tool.label .. " is still running")
        return true
    end
    return false
end

local function countLaunch()
    app.launches = app.launches + 1
    if IRTest then
        IRTest.report("launches", tostring(app.launches))
    end
end

-- @p spawnTool defaults to IREngine.spawnTool, whose requests run in the
-- active root.
local function spawn(kind, label, request, onExit, spawnTool)
    local ok, handle = pcall(spawnTool or IREngine.spawnTool, request)
    if not ok then
        app.log(label .. " failed to start: " .. tostring(handle))
        return false
    end
    countLaunch()
    app.tool = { kind = kind, label = label, handle = handle, onExit = onExit }
    app.log(label .. " started")
    return true
end

function app.build(creation, targetName, onSuccess)
    if busy("BUILD " .. targetName) or not app.confirmRoot(creation.root, "BUILD " .. targetName) then
        return
    end
    spawn("build", "BUILD " .. targetName, { tool = "ir-build", target = targetName },
        function(code)
            app.log(string.format("BUILD %s exit %d", targetName, code))
            if IRTest then
                IRTest.report("buildExit", targetName .. "=" .. code)
            end
            app.rescan()
            if code == 0 and onSuccess then
                onSuccess()
            elseif onSuccess then
                app.log("RUN " .. targetName .. " cancelled: the build failed")
            end
        end)
end

-- @p creation's target as the latest scan has it.
local function findTargetState(creation, targetName)
    local current = app.byDir[creation.dir]
    for _, target in ipairs(current and current.targets or {}) do
        if target.name == targetName then
            return target
        end
    end
    return nil
end

-- Builds `<target>Package`, the target irreden_package_target adds, in the
-- creation's root. The archive path is what the rescan finds in that root's
-- build tree, never one predicted here.
function app.package(creation, targetName)
    local label = "PACKAGE " .. targetName
    if busy(label) or not app.confirmRoot(creation.root, label) then
        return
    end
    spawn("package", label, { tool = "ir-build", target = targetName .. "Package" },
        function(code)
            app.log(string.format("%s exit %d", label, code))
            if IRTest then
                IRTest.report("packageExit", targetName .. "=" .. code)
            end
            app.rescan()
            if code ~= 0 then
                return
            end
            local target = findTargetState(creation, targetName)
            if target and target.packagePath ~= "" then
                app.log(label .. " archive " .. target.packagePath)
            else
                app.log(label .. ": no archive found in the build directory")
            end
        end)
end

function app.run(index, forceBuild)
    local creation = app.selected()
    if not creation or not creation.manifest or not creation.targets[index] then
        return
    end
    local target = creation.targets[index]
    if busy("RUN " .. target.name) or app.pendingRun or
        not app.confirmRoot(creation.root, "RUN " .. target.name) then
        return
    end
    local argv = { target.name }
    local args, errorMessage = details.arguments(app.details)
    if not args then
        details.revealProblem(app, app.details)
        app.log(errorMessage)
        return
    end
    for argIndex = 1, #args do
        argv[#argv + 1] = args[argIndex]
    end
    local function queue()
        app.pendingRun = { target = target.name, argv = argv, root = creation.root }
    end
    local buildFirst = forceBuild and "building first"
        or not target.built and "not built yet, building first"
        or target.rebuildSuggested and "out of date, building first"
    if buildFirst then
        app.log("RUN " .. target.name .. ": " .. buildFirst)
        app.build(creation, target.name, queue)
    else
        queue()
    end
end

local function handOff(pending)
    if not app.confirmRoot(pending.root, "RUN " .. pending.target) then
        return
    end
    app.log("RUN " .. table.concat(pending.argv, " "))
    countLaunch()
    local ok, result = pcall(IREngine.handOff, { argv = pending.argv })
    local text
    if not ok then
        text = pending.target .. " could not start: " .. tostring(result)
    elseif not result.supported then
        text = pending.target .. " not run: hand-off is unavailable outside ir-run" ..
            " (start the launcher with ir-launcher)"
    else
        local outcome = string.format("verdict %s exit %s",
            tostring(result.verdict or "-"), tostring(result.exitCode or "-"))
        local problem = result.error or ""
        if problem:find("^missing library ") then
            -- The result label is cut at its width, so the cause comes first.
            text = string.format("%s %s, %s", pending.target, problem, outcome)
        else
            text = pending.target .. " " .. outcome .. (problem ~= "" and " (" .. problem .. ")" or "")
        end
    end
    app.log("RUN " .. text)
    logPanel.setResult(app.logView, text)
    if IRTest then
        IRTest.report("verdict", ok and result.verdict or "")
        IRTest.report("lastRun", text)
    end
    app.rescan()
end

-- @p root is the creation root @p path belongs to, or nil for a launcher-owned
-- file, which IRLauncher.spawnBaseTool opens without touching the active root.
local function openTool(tool, root, path, label)
    if busy(label) or (root and not app.confirmRoot(root, label)) then
        return
    end
    local request = { tool = tool, path = path }
    if tool == "editor" then
        local editor = settingsModule.effectiveEditor(app.settings)
        if not editor then
            app.log(label .. ": neither cursor nor code is on PATH")
            return
        end
        request.editor = editor
    end
    spawn(tool, label, request, function(code)
        if code ~= 0 then
            app.log(string.format("%s exit %d", label, code))
        end
    end, not root and IRLauncher.spawnBaseTool or nil)
end

function app.openInEditor(root, path)
    openTool("editor", root, path, "OPEN " .. path)
end

function app.openFolder(root, path)
    openTool("open-folder", root, path, "FOLDER " .. path)
end

function app.openLogInEditor()
    local runDir = IRLauncher.runDir()
    if not runDir then
        app.log("OPEN LOG: the run directory is outside the tool root")
        return
    end
    if not IRFile.writeText(LOG_FILE, logPanel.text(app.logView)) then
        app.log("OPEN LOG: could not write " .. LOG_FILE)
        return
    end
    openTool("editor", nil, runDir .. "/" .. LOG_FILE, "OPEN LOG")
end

function app.openSettings()
    if app.settings.open then
        return
    end
    app.discoveredRoots = app.discover()
    app.reportRoots()
    details.clear(app.details)
    settingsModule.start(app, app.settings)
end

function app.closeSettings()
    settingsModule.close(app.settings)
    app.refreshDetails()
end

function app.showSettings()
    settingsModule.show(app, app.settings)
end

-- Opens the branch chooser on nested checkout @p id, or closes it when it is
-- already there.
function app.toggleCheckout(id)
    local settings = app.settings
    if settings.open and settings.onCheckouts and settings.checkoutPage.id == id then
        app.closeSettings()
        return
    end
    if not settings.open then
        app.discoveredRoots = app.discover()
        app.reportRoots()
        details.clear(app.details)
    end
    settingsModule.start(app, settings, id)
end

-- The time the branches' ages count from. A scripted run reads committed
-- reports, whose commits would otherwise age with the day it runs on.
function app.now()
    return IRLauncher.scripted() and SCRIPTED_NOW or IRLauncher.now()
end

-- Asks the supervisor to put nested checkout @p id on @p branch, both by name
-- and checked against the newest report. The window closes; the supervisor
-- switches and opens the launcher again.
function app.switchCheckout(id, branch)
    local what = "CHECKOUT " .. id
    local record = app.checkouts.byId[id]
    local refusal = not record and "it is no longer here" or checkouts.refusal(record, branch)
    if refusal then
        app.log(what .. ": " .. refusal)
        return
    end
    if busy(what) or app.pendingRun then return end
    settingsModule.save(app.settings)
    if IRTest then IRTest.report("checkoutRequest", id .. "|" .. branch) end
    local request = IRLauncher.requestCheckoutSwitch
    local failure = request and request(id, branch) or (IRTest and "" or "no supervisor takes the request")
    app.log(what .. (failure == "" and ": switching to " .. branch or ": " .. failure))
end

function app.revertSettings()
    app.discoveredRoots = app.discover()
    settingsModule.load(app.settings, app.discoveredRoots)
    -- Load already fell back to `.` for a stored root that is gone.
    local active = app.settings.activeRoot
    app.settings.activeRoot = nil
    if not app.confirmRoot(active, "REVERT") then
        app.settings.activeRoot = active
    end
    app.selectedDir = nil
    app.rescan()
    app.refreshPicker()
    local layout = app.settings.layout ~= "" and app.settings.layout or app.defaultLayout
    if layout and not IRLayout.deserialize(layout) then
        app.log("settings layout could not be restored")
    end
    app.tree.collapsed = app.settings.collapsed
    settingsModule.show(app, app.settings)
    app.reportRoots()
    catalogView.rebuild(app, app.tree)
    app.log("settings reverted to the saved copy")
end

-- Header: title, settings, the supervised-only update button, and the banner.
local headerWidgets = {}

local function fixtureCaptions()
    if app.settings.showFixtures then
        return { "Fixtures: on" }
    end
    return { string.format("Fixtures: off (%d hidden)", catalogView.hiddenCount(app)),
        "Fixtures: off" }
end

local function stripEntries()
    local entries, key = {}, {}
    for index, record in ipairs(app.checkouts.records) do
        entries[index] = { name = record.id, branch = checkouts.place(record) }
        key[index] = record.id .. "=" .. entries[index].branch
    end
    return entries, table.concat(key, "\n")
end

local function buildStrip(width, widgets)
    local entries, key = stripEntries()
    app.stripKey = key
    L.updateStrip(width, entries, app.stripPage)
    if #entries == 0 then return end
    widgets[#widgets + 1] = IRGui.makePanel(0, L.header.h, width, L.stripH, "", true)
    local captions = {}
    local function button(name, b, onClick)
        widgets[#widgets + 1] = WidgetList.mark(name, IRGui.makeButton(b.x, b.y, b.w, b.h, b.text, onClick, SMALL))
    end
    for slot, b in ipairs(L.strip.buttons) do
        local id = app.checkouts.records[b.index].id
        captions[slot] = b.text
        button("checkout" .. b.index - 1, b, function() app.toggleCheckout(id) end)
    end
    if L.strip.next then
        button("checkoutsBack", L.strip.back, function() app.turnStrip(-1) end)
        button("checkoutsNext", L.strip.next, function() app.turnStrip(1) end)
    end
    if IRTest then IRTest.report("checkoutStrip", table.concat(captions, "|")) end
end

local function buildHeader(width)
    local banner = app.updateStatus.row
    local fixtures = fixtureCaptions()
    app.fixtureCaption = fixtures[1]
    L.updateHeader(width, banner, app.updateStatus.windowsShortcut, fixtures)
    WidgetList.clear(headerWidgets)
    local widgets = headerWidgets
    buildStrip(width, widgets)
    widgets[#widgets + 1] = IRGui.makePanel(L.header.x, L.header.y, L.header.w, L.header.h, "", true)
    local name, product, hint = L.header.name, L.header.product, L.header.hint
    widgets[#widgets + 1] = IRGui.makeLabel(name.x, name.y, "Irreden", L.accent, L.title)
    if product then
        widgets[#widgets + 1] = IRGui.makeLabel(product.x, product.y, "Launcher", nil, L.heading)
    end
    if hint then
        widgets[#widgets + 1] = IRGui.makeLabel(hint.x, hint.y, hint.text, L.muted, L.body)
    end
    local hs = L.header.settings
    widgets[#widgets + 1] = WidgetList.mark("settings", IRGui.makeButton(hs.x, hs.y, hs.w, hs.h,
        "Settings", function() app.openSettings() end, SMALL))
    local hf = L.header.fixtures
    widgets[#widgets + 1] = WidgetList.mark("fixtures", IRGui.makeButton(hf.x, hf.y, hf.w, hf.h,
        hf.text, function() app.toggleFixtures() end, SMALL))
    if IRLauncher.requestUpdate then
        local hu, caption = L.header.update, L.header.updateText
        widgets[#widgets + 1] = IRGui.makeButton(hu.x, hu.y, hu.w, hu.h, caption, function()
            if busy(caption) or app.pendingRun then return end
            settingsModule.save(app.settings)
            IRLauncher.requestUpdate()
        end, SMALL)
    end
    if banner then
        local hb, ho = L.header.banner, L.header.openLog
        app.bannerLabel = IRGui.makeLabel(hb.x, hb.y, hb.text, L.warning, SMALL)
        widgets[#widgets + 1] = app.bannerLabel
        if ho then
            widgets[#widgets + 1] = IRGui.makeButton(ho.x, ho.y, ho.w, ho.h, "UPDATE LOG", function()
                openTool("editor", nil, banner.log, "OPEN " .. banner.log)
            end, SMALL)
        end
    end
    if IRTest then
        IRTest.report("updateRow", banner and L.header.banner.text or "none")
        IRTest.report("updateLog", banner and banner.log or "none")
        IRTest.report("updateButton", IRLauncher.requestUpdate and L.header.updateText or "none")
    end

    app.refreshPicker()
end

-- Shows the page of nested checkouts @p step further on.
function app.turnStrip(step)
    app.stripPage = L.strip.page + step
    buildHeader(L.header.w)
end

-- Rebuilds the header only when the fixtures caption moved, so a rescan never
-- closes an open worktree picker. A window too short for a header has none.
function app.refreshHeader()
    if #headerWidgets > 0 and fixtureCaptions()[1] ~= app.fixtureCaption then
        buildHeader(L.header.w)
    end
end

-- Returns true when the supervisor's status changed and the header is to be
-- built again. A build's progress only rewrites the row's text in place: a
-- rebuilt header closes an open worktree picker.
local function pollUpdateStatus()
    local status, textOnly = updateStatus.poll(app.updateStatus, IRLauncher.startupSeconds(),
        IRLauncher.scripted(), function() return IRLauncher.supervisorFile(false) end)
    if not status then
        return false
    end
    local banner = L.header and L.header.banner
    if textOnly and banner and #headerWidgets > 0 then
        if banner.wide then
            banner.text = app.updateStatus.row.full
            IRGui.setLabelText(app.bannerLabel, banner.text)
            if IRTest then IRTest.report("updateRow", banner.text) end
        end
        return false
    end
    if status.mode == "windows" then
        app.log(status.reason)
    elseif app.updateStatus.row and status.state ~= "checking" then
        app.log("UPDATE " .. status.state .. ": " .. status.reason)
    end
    return true
end

-- A nested checkout the supervisor moved holds other manifests, so the
-- catalog is read again; a move during the startup scan waits for its end.
local function pollCheckouts()
    local change = checkouts.poll(app.checkouts, IRLauncher.startupSeconds(),
        IRLauncher.scripted(), function() return IRLauncher.supervisorFile(true) end)
    if not change then
        return
    end
    for _, line in ipairs(change.lines) do
        app.log(line)
    end
    if change.rescan then
        if app.loading then
            app.rescanAfterStartup = true
        else
            app.rescan()
        end
    end
    if app.settings.open then
        settingsModule.show(app, app.settings)
    end
end

-- The header is built again when a nested checkout came, went or changed
-- branch, and the dock tree then takes what its row leaves.
local function fitWindow(metricsChanged)
    local top = L.dockTop
    local width, height = IRLauncher.fitWindow(top)
    if height <= top or width <= 0 then return end
    local _, key = stripEntries()
    if width == L.header.w and #headerWidgets > 0 and not metricsChanged and key == app.stripKey then return end
    buildHeader(width)
    if L.dockTop ~= top then IRLauncher.fitWindow(L.dockTop) end
end
pollUpdateStatus()
if IRTest then IRTest.report("checkoutRequest", "none") end
pollCheckouts()
fitWindow()

-- Keyboard: / focuses the filter, Enter runs the selected target's preset, B
-- builds it, Escape clears the filter and the selection. A focused text input
-- captures keys, so typing into the filter never fires these.
local KEY, PRESSED = IRInput.InputType.KEY_MOUSE, IRInput.ButtonStatus.PRESSED
IRCommand.createCommand(KEY, PRESSED, IRInput.Key.F5, function()
    IREntity.deferredCall(function()
        if app.loading or busy("Refresh") then return end
        app.rescan()
    end)
end, nil, nil, "Refresh", "Refresh target build status")
IRCommand.createCommand(KEY, PRESSED, IRInput.Key.SLASH, function()
    IRGui.focus(app.tree.filter)
end, nil, nil, "Filter", "Focus the catalog filter")
IRCommand.createCommand(KEY, PRESSED, IRInput.Key.ENTER, function()
    app.run(app.selectedTarget)
end, nil, nil, "Run", "Run the selected target with its current preset")
IRCommand.createCommand(KEY, PRESSED, IRInput.Key.B, function()
    local creation = app.selected()
    if creation and creation.targets[app.selectedTarget] then
        app.build(creation, creation.targets[app.selectedTarget].name)
    end
end, nil, nil, "Build", "Build the selected target")
IRCommand.createCommand(KEY, PRESSED, IRInput.Key.ESCAPE, function()
    app.selectedDir = nil
    catalogView.clearFilter(app, app.tree)
    app.refreshDetails()
end, nil, nil, "Clear", "Clear the filter and the selection")

-- Called once a close is accepted, while the dock tree is still live. Before
-- the first reflow the tree holds no size the user has seen.
function IRLauncher.onClose()
    if app.defaultLayout and not settingsModule.saveLayout(app.settings) then
        error("the panel layout could not be saved")
    end
end

local C_LauncherTick = IRComponent.register("LauncherTick", { n = 0 })
IREntity.singleton(C_LauncherTick)

-- Leave unaffected widgets (including focus and pointer state) in place
-- while a neighboring splitter moves.
local function changed(r, x, y, w, h)
    return r.x ~= x or r.y ~= y or r.w ~= w or r.h ~= h
end

local function reflow()
    local metricsChanged = L.refreshMetrics()
    fitWindow(metricsChanged)
    local revision = IRLayout.revision()
    if revision ~= app.layoutRevision or metricsChanged then
        app.layoutRevision = revision
        app.defaultLayout = app.defaultLayout or IRLayout.serialize()
        local tx, ty, tw, th = IRLayout.leafRect(app.tree.panel)
        local dx, dy, dw, dh = IRLayout.leafRect(app.details.panel)
        local ax, ay, aw, ah = IRLayout.leafRect(app.assetBrowser.panel)
        local lx, ly, lw, lh = IRLayout.leafRect(app.logView.panel)
        local treeChanged = metricsChanged or changed(L.tree, tx, ty, tw, th)
        local detailsChanged = metricsChanged or changed(L.details, dx, dy, dw, dh)
        local assetsChanged = metricsChanged or changed(L.assets, ax, ay, aw, ah)
        local logChanged = metricsChanged or changed(L.log, lx, ly, lw, lh)
        L.update(
            { x = tx, y = ty, w = tw, h = th },
            { x = dx, y = dy, w = dw, h = dh },
            { x = ax, y = ay, w = aw, h = ah },
            { x = lx, y = ly, w = lw, h = lh })
        if treeChanged then catalogView.reflow(app, app.tree) end
        if detailsChanged then
            if app.settings.open then
                settingsModule.show(app, app.settings)
            else
                details.reflow(app, app.details)
            end
        end
        if assetsChanged then assetsModule.reflow(app.assetBrowser) end
        if logChanged then
            logPanel.reflow(app.logView, app)
            logPanel.render(app.logView)
        end
        if IRTest then
            local last = app.layoutWidths[#app.layoutWidths]
            if last ~= tw then
                app.layoutWidths[#app.layoutWidths + 1] = tw
            end
            IRTest.report("layoutWidths", table.concat(app.layoutWidths, "|"))
            IRTest.report("layoutPanelXs", string.format("%d|%d", ax, dx))
            IRTest.report("layoutSwappedXs", string.format("%d|%d", tw + 6, L.header.w - 136))
            -- Each `placed` rect is copied when its zone last built that widget,
            -- so a zone that skipped its reflow reports its old leaf here.
            local function inside(r, x, y, w, h)
                return r ~= nil and r.x >= x and r.y >= y and r.x + r.w <= x + w and
                    r.y + r.h <= y + h
            end
            local detailsPlaced = app.settings.open and app.settings.placed or app.details.placed
            local preview = app.assetBrowser.preview.placed
            local contained = inside(app.tree.placed, tx, ty, tw, th) and
                inside(detailsPlaced, dx, dy, dw, dh) and
                inside(preview, ax, ay, aw, ah) and
                inside(app.logView.placed, lx, ly, lw, lh)
            IRTest.report("layoutContained", contained and "true" or "false")
            local function text(r)
                return r and string.format("%d,%d,%d,%d", r.x, r.y, r.w, r.h) or "none"
            end
            IRTest.report("layoutPreviewRect", text(preview))
            IRTest.report("layoutPreviewSlot", text(L.assets.preview))
        end
    end
    if IRTest and app.settings.layout ~= "" then
        IRTest.report("layoutRestored",
            IRLayout.serialize() == app.settings.layout and "true" or "false")
    end
end

-- Resize the preview and its controls before either is drawn this frame.
IRSystem.insertSystemBefore(IRTime.RENDER, IRSystem.registerSystem({
    name = "LauncherLayout",
    components = { C_LauncherTick },
    tick = function()
        IREntity.deferredCall(reflow)
    end,
}), IRSystem.findSystem(IRSystem.SystemName.SYNC_VIEWPORT_SUBJECTS))

local function poll()
    if app.loading then app.pollStartup() end
    if pollUpdateStatus() then buildHeader(L.header.w) end
    pollCheckouts()
    local tool = app.tool
    if tool then
        local lines = tool.handle:poll()
        for index = 1, #lines do
            app.log(lines[index])
        end
        local code = tool.handle:exit()
        if code ~= nil then
            app.tool = nil
            tool.onExit(code)
        end
    end
    catalogView.pollFilter(app, app.tree)
    if picker.id then
        local selected = IRGui.dropdownSelected(picker.id)
        if selected ~= picker.selected and selected > 0 then
            picker.selected = selected
            app.switchRoot(picker.roots[selected])
        end
    end
    details.pollPresets(app, app.details)
    if settingsModule.poll(app.settings) then settingsModule.show(app, app.settings) end
    assetsModule.poll(app.assetBrowser)
    logPanel.render(app.logView)
end

IRSystem.appendSystem(IRTime.RENDER, IRSystem.registerSystem({
    name = "LauncherPoll",
    components = { C_LauncherTick },
    tick = function()
        IREntity.deferredCall(poll)
    end,
}))

-- Hand-offs start from INPUT, never inside the render pipeline the GPU drain
-- would cut in half.
IRSystem.appendSystem(IRTime.INPUT, IRSystem.registerSystem({
    name = "LauncherHandOff",
    components = { C_LauncherTick },
    tick = function()
        IRLauncher.dragActivity(activity)
        IREntity.deferredCall(function()
            catalogView.scrollInput(app, app.tree)
            details.scrollInput(app, app.details)
            assetsModule.scrollInput(app.assetBrowser)
            settingsModule.scrollInput(app, app.settings)
        end)
        local pending = app.pendingRun
        if pending and not app.tool then
            app.pendingRun = nil
            IREntity.deferredCall(function()
                handOff(pending)
            end)
        end
    end,
}))

if not app.confirmRoot(app.settings.activeRoot, "ROOT") then
    app.settings.activeRoot = BASE_ROOT
    app.confirmRoot(BASE_ROOT, "ROOT")
    assetsModule.setRoot(app.assetBrowser, app.assetRoot())
end
assetsModule.report(app.assetBrowser)
local function restoreSelection()
    local root = app.settings.activeRoot
    local last = app.optionStore and IRSave.get(app.optionStore, "last|" .. root)
    local saved = type(last) == "table" and app.byDir[last[1]]
    if saved and saved.root == root and saved.manifest then
        for index, target in ipairs(saved.targets) do
            if target.name == last[2] then
                app.selectedDir, app.selectedTarget = saved.dir, index
                app.details.reveal = true
                catalogView.rebuild(app, app.tree)
                app.refreshDetails()
                return
            end
        end
    end
    for _, row in ipairs(app.tree.rows) do
        local creation = row.creation
        if creation and creation.root == root and creation.manifest and
            (row.pinned or creation.dir == "creations/editors/voxel_editor") then
            app.select(creation.dir)
            break
        end
    end
end

local function finishStartup()
    restoreSelection()
    app.refreshPicker()
    app.log(string.format("catalog: %d creations under %s", #app.creations,
        app.fixtureCatalog and CATALOG_ROOT or table.concat(app.rootList(), ", ")))
    app.reportRoots()
end

function app.pollStartup()
    local ok, catalog = pcall(IRLauncher.pollCatalogScan)
    if ok and not catalog then
        local phase = math.floor(IRLauncher.startupSeconds() * 3) % 4
        if app.details.loadingLabel and phase ~= app.loadingPhase then
            IRGui.setLabelText(app.details.loadingLabel, "Loading projects" .. string.rep(".", phase))
            app.loadingPhase = phase
        end
        return
    end
    app.loading = false
    if ok then
        app.applyCatalog(catalog)
        finishStartup()
        if app.rescanAfterStartup then
            app.rescanAfterStartup = nil
            app.rescan()
        end
    else
        app.log("Catalog scan failed - " .. tostring(catalog))
        app.refreshDetails()
    end
end

-- Scripted sessions require a deterministic catalog on their first tick.
if app.optionStore and pcall(IRLauncher.startCatalogScan, app.rootList()) then
    app.loading = true
    app.log("Scanning for projects...")
    app.refreshDetails()
else
    app.rescan()
    finishStartup()
end
if IRLauncher.session() == "asset_preview" or IRLauncher.session() == "dockspace_roundtrip" then
    assetsModule.previewIndex(app.assetBrowser, "voxel_set", 1)
end
if IRLauncher.session() == "details_build" then
    -- Exercise the actual parser binding without inheriting this session's flags.
    local Options = require("options")
    assert(IRLauncher.isInteger("-2147483648") and not IRLauncher.isInteger("2147483648"))
    assert(not IRLauncher.isInteger("1.2") and not IRLauncher.isInteger("2ms"))
    assert(IRLauncher.isFloat("-1.25e-2") and not IRLauncher.isFloat("nan"))
    assert(not IRLauncher.isFloat("1e100") and not IRLauncher.isFloat("1.2x"))
    local model = Options.new("", {})
    local fields = model.byName
    assert(not fields["--gui-session"] and not fields["--catalog-root"])
    local capture = fields["--auto-screenshot"]
    assert(capture.kind == "optionalInt" and capture.bare > 0 and capture.value == "")
    assert(fields["--window-mode"].choices[1] == "normal")
    Options.select(capture, 2)
    assert(table.concat(Options.argv(model, "hidden"), "|") == "--auto-screenshot|--window-mode|hidden")
end
if IRLauncher.session() == "thumbnail_chain" then
    local names = { "thumb_manifest", "thumb_reference", "thumb_screenshot", "thumb_none" }
    local paths = {}
    for _, name in ipairs(names) do
        local dir = "creations/launcher/test/fixture_root/creations/" .. name
        paths[#paths + 1] = details.thumbnailFor(app.byDir[dir], IRLauncher.preset(),
            app.assetBrowser.index)
    end
    local labels = {}
    local probes = {}
    for index, path in ipairs(paths) do
        labels[index] = path:match("([^/]+)$") or path
        local image = IRGui.makeImage(210 + (index - 1) * 70, 300, 64, 48, path)
        probes[index] = IRTest.imageProbe(image)
    end
    IRTest.report("thumbnailChain", table.concat(labels, "|"))
    IRTest.report("thumbnailProbes", table.concat(probes, "|"))
end
if IRLauncher.session() == "multi_root" then
    -- The legacy preset migration over this session's catalog: the exact
    -- base-root target name migrates once, a renamed-away name is dropped.
    local probe = settingsModule.new("launcher_migration_probe")
    probe.legacyPresets = { IRLauncherStub = 2, IRLauncherStubRenamed = 3 }
    settingsModule.migrateLegacyPresets(probe, app.creations)
    local migrated = {}
    for key, value in pairs(probe.presets) do
        migrated[#migrated + 1] = key .. "=" .. value
    end
    table.sort(migrated)
    IRTest.report("legacyMigration", table.concat(migrated, ",") .. "|legacy=" ..
        tostring(next(probe.legacyPresets) == nil and 0 or 1))
end
if IRTest then
    IRTest.report("sessionStart", SESSION)
    IRTest.report("launches", "0")
end
