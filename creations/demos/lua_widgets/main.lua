-- lua_widgets: build a panel + labels + two buttons ENTIRELY from Lua,
-- with a Lua onClick that fires on click (via WIDGET_LUA_DISPATCH), a
-- polling button read with IRGui.wasClicked from a Lua system, and a hover
-- label written by IRInput.onEntityHovered / onEntityUnhovered handlers (via
-- ENTITY_HOVER_DETECT). No per-creation C++ binding — every widget and handler
-- comes from the engine IRGui / IRInput surface.
--
-- Coords are in GUI-canvas trixels. The C++ GUI-test harness clicks at the
-- buttons' screen-px centers (see main_lua.cpp kOnClickEvents / kPollEvents).

local panel = IRGui.makePanel(40, 60, 560, 280, "LUA WIDGETS")
local title = IRGui.makeLabel(60, 92, "BUILT ENTIRELY FROM LUA")

-- Button A — a Lua onClick fires on click (the new WIDGET_LUA_DISPATCH path).
local clickCount = 0
local onClickButton = IRGui.makeButton(80, 140, 240, 100, "CLICK ME", function(id)
    clickCount = clickCount + 1
    -- wasClicked(id) reads the same fireAction_ the dispatch just consumed, so
    -- it is true inside the handler — exercises the polling binding too.
    print("LUA_WIDGETS onClick fired id=" .. id ..
          " wasClicked=" .. tostring(IRGui.wasClicked(id)) ..
          " count=" .. clickCount)
    IRTest.onClickFired()
end)

-- Button B — NO onClick; proven via a Lua system that polls IRGui.wasClicked.
local pollButton = IRGui.makeButton(340, 140, 200, 100, "POLL ME")

-- Hover label — names the button under the cursor, empty when none is.
local hoverLabel = IRGui.makeLabel(60, 280, "")
local hoverNames = { [onClickButton] = "CLICK ME", [pollButton] = "POLL ME" }
IRInput.onEntityHovered(function(id)
    local wx, wy, wz = IRInput.mouseWorldPosAt({ 7, -3, 2 })
    local sx, sy = IRInput.mouseIsoScreen()
    IRTest.cursorPosition(wx, wy, wz, sx, sy, 7, -3, 2)
    IRGui.setLabelText(hoverLabel, "HOVERING " .. (hoverNames[id] or "?"))
end)
IRInput.onEntityUnhovered(function()
    IRGui.setLabelText(hoverLabel, "")
end)

-- Hand the widget ids back to the C++ GUI-test harness for its assertions.
IRTest.setButtons(onClickButton, pollButton, hoverLabel)

-- Paired value row: the slider owns no hidden value synchronization, but a
-- track-body double-click restores the pre-click slider value and moves
-- keyboard focus to this field on the following INPUT frame.
local pairedField = IRGui.makeNumberField(490, 302, 60, 24, 0.5, 0, 1, 0.1)
local pairedSlider = IRGui.makeSlider(
    340, 296, 140, 34, "PAIR", 0, 1, 0.5, nil,
    { default = 0.25, step = 0.1, fieldId = pairedField }
)
IRTest.setPairedValueRow(pairedSlider, pairedField)

-- A pure-polling Lua creation: a singleton-backed system that ticks once per
-- frame and polls wasClicked on the poll button — no onClick callback.
local C_PollTick = IRComponent.register("LuaWidgetsPollTick", { n = 0 })
IREntity.singleton(C_PollTick)
local pollSys = IRSystem.registerSystem({
    name = "LuaWidgetsPoll",
    components = { C_PollTick },
    tick = function(arch)
        if IRGui.wasClicked(pollButton) then
            print("LUA_WIDGETS poll observed wasClicked button=" .. pollButton)
            IRTest.onPollFired()
        end
    end,
})
IRSystem.appendSystem(IRTime.UPDATE, pollSys)

-- Layout sanity: the GUI canvas size is reachable from Lua.
local gw, gh = IRRender.getGuiCanvasSize()
local sx, sy = IRGui.glyphStep()
print("LUA_WIDGETS gui canvas=" .. gw .. "x" .. gh .. " glyphStep=" .. sx .. "x" .. sy)

-- Portrait: a secondary viewport pinned inside its own panel, viewing one world
-- cube through its own camera at zoom 16 while the world camera stays at 1.
-- The viewport is created, moved, resized, re-zoomed and retargeted from Lua.
local firstSubject = IRTest.spawnCube(-14, 2, 0, 3, 230, 90, 60)
local secondSubject = IRTest.spawnCube(2, -14, 0, 3, 60, 140, 230)
IRGui.makePanel(40, 340, 200, 300, "PORTRAIT")
local portrait = IRRender.createViewport({ x = 50, y = 370, width = 180, height = 260, zoom = 16 })
IRRender.setViewportSubject(portrait, firstSubject)
IRTest.setPortrait(portrait, firstSubject, secondSubject)

local retargetButton = IRGui.makeButton(260, 500, 240, 100, "RETARGET", function(id)
    local x, y, width, height, zoom = 60, 380, 160, 240, 8
    IRRender.setViewportRect(portrait, x, y, width, height)
    IRRender.setViewportCamera(portrait, zoom, 0)
    IRRender.setViewportSubject(portrait, secondSubject)
    IRTest.onPortraitRetargeted(x, y, width, height, zoom)
end)

-- A selectable row: a label drawn by its own widget, and an invisible hit
-- region over the whole row that hovers and clicks as one unit. The region's
-- handlers repaint the label, so the label stays the visual indicator.
local ROW_TEXT = "ROW HIT REGION"
local rowLabel = IRGui.makeLabel(270, 422, ROW_TEXT)
local rowRegion = IRGui.makeHitRegion(260, 410, 330, 30, {
    onHover = function(id)
        IRGui.setLabelText(rowLabel, "> " .. ROW_TEXT)
        IRTest.rowHovered(id)
    end,
    onUnhover = function(id)
        IRGui.setLabelText(rowLabel, ROW_TEXT)
        IRTest.rowUnhovered(id)
    end,
    onClick = function(id)
        IRTest.rowClicked(id)
    end,
})
IRTest.setRowRegion(rowRegion)

-- A wheel-scrolled list: three visible labels over a window into SCROLL_ROWS
-- rows. IRInput.scrollDelta() is not hover-gated, so the panel gates it on its
-- own hit region: the window only moves while the pointer is over the region.
local SCROLL_ROWS, SCROLL_VISIBLE = 12, 3
local scrollTop, scrollHovered = 0, false
local scrollLabels = {}
local function scrollRowText(slot)
    return string.format("SCROLL ROW %02d", scrollTop + slot)
end
for slot = 1, SCROLL_VISIBLE do
    scrollLabels[slot] = IRGui.makeLabel(270, 326 + slot * 16, scrollRowText(slot))
end
local scrollRegion = IRGui.makeHitRegion(260, 335, 330, 70, {
    onHover = function() scrollHovered = true end,
    onUnhover = function() scrollHovered = false end,
})
IRTest.setScrollFirstRow(scrollLabels[1])

local C_ScrollTick = IRComponent.register("LuaWidgetsScrollTick", { n = 0 })
IREntity.singleton(C_ScrollTick)
IRSystem.appendSystem(IRTime.UPDATE, IRSystem.registerSystem({
    name = "LuaWidgetsScroll",
    components = { C_ScrollTick },
    tick = function()
        local steps = IRInput.scrollDelta()
        if not scrollHovered or steps == 0 then
            return
        end
        -- A positive step is the wheel rolling up: the window moves toward row 1.
        scrollTop = math.max(0, math.min(SCROLL_ROWS - SCROLL_VISIBLE, scrollTop - steps))
        for slot = 1, SCROLL_VISIBLE do
            IRGui.setLabelText(scrollLabels[slot], scrollRowText(slot))
        end
    end,
}))

local undoSliderStart = 0.25
local undoSlider = IRGui.makeSlider(80, 305, 240, 24, "UNDOABLE", 0, 1, undoSliderStart, IRText.Size.SMALL)
IRTest.setUndoSlider(undoSlider, undoSliderStart)
local undoSliderLast = undoSliderStart
local C_UndoSliderPoll = IRComponent.register("LuaWidgetsUndoSliderPoll", { n = 0 })
IREntity.singleton(C_UndoSliderPoll)
IRSystem.appendSystem(IRTime.UPDATE, IRSystem.registerSystem({
    name = "LuaWidgetsUndoSliderPoll",
    components = { C_UndoSliderPoll },
    tick = function()
        local current = IRGui.sliderValue(undoSlider)
        if current ~= undoSliderLast then
            local before, after = undoSliderLast, current
            IRUndo.push{
                label = "LUA SLIDER",
                coalesce = "lua_widgets.slider",
                undo = function()
                    IRGui.setSliderValue(undoSlider, before)
                    undoSliderLast = before
                end,
                redo = function()
                    IRGui.setSliderValue(undoSlider, after)
                    undoSliderLast = after
                end,
            }
            undoSliderLast = current
            IRTest.undoSliderChanged(current)
        end
    end,
}))

-- A 20-item dropdown: longer than the 8-row window an open dropdown shows, so
-- the wheel scrolls its items while the camera zoom stays put.
local dropdownItems = {}
for i = 1, 20 do
    dropdownItems[i] = string.format("OPTION %02d", i)
end
local dropdown = IRGui.makeDropdown(510, 450, 120, 20, dropdownItems)
IRTest.setDropdown(dropdown)

-- A 40-item dropdown near the canvas bottom: its 8-row window has no room
-- below the header, so the strip opens upward and stays on the canvas. Alt+P
-- opens it from the keyboard (no hint badge, so the hint count stays four).
local longDropdownItems = {
    "GAIN", "COLOR", "CUTOFF", "FLOW", "LOW PASS", "RESONANCE", "ATTACK", "DECAY",
    "SUSTAIN", "RELEASE", "DRIVE", "MIX", "PAN", "WIDTH", "RATE", "DEPTH", "PHASE",
    "FEEDBACK", "TONE", "LEVEL", "PITCH", "FINE", "COARSE", "GLIDE", "SYNC", "MODE",
    "SHAPE", "SLOPE", "RANGE", "OFFSET", "SPEED", "AMOUNT", "THRESHOLD", "RATIO",
    "KNEE", "MAKEUP", "INPUT", "OUTPUT", "BYPASS", "LINK"
}
local longDropdown = IRGui.makeDropdown(20, 664, 180, 20, longDropdownItems, 1, 20, IRText.Size.SMALL)
IRGui.setHotkey(longDropdown, { key = IRInput.Key.P, mods = IRInput.Modifier.ALT })
IRTest.setLongDropdown(longDropdown)

-- A 60-row scrolling list bound from Lua: selecting row 40 reveals it, and the
-- wheel scrolls the window without moving the selection.
local LONG_LIST_SELECTED = 40
local longListItems = {}
for i = 1, 60 do
    longListItems[i] = string.format("ROW %02d", i)
end
local longList = IRGui.makeList(370, 606, 120, 72, longListItems, LONG_LIST_SELECTED, IRText.Size.SMALL)
IRTest.setLongList(longList, LONG_LIST_SELECTED)

-- An action registered from Lua. Its key (J), the PULSE button and
-- IRCommand.invokeAction run the same function; the button's Alt badge shows
-- whatever key the action resolves to, including a user's own.
local pulses = 0
local pulseLabel = IRGui.makeLabel(170, 28, "PULSES 0")
IRCommand.registerAction{
    id = "lua_widgets.pulse",
    label = "PULSE",
    section = "DEMO",
    description = "COUNT ONE PULSE",
    keys = { "J" },
    run = function()
        pulses = pulses + 1
        IRGui.setLabelText(pulseLabel, "PULSES " .. pulses)
        IRTest.actionPulsed(pulses)
    end,
}
local pulseButton = IRGui.makeButton(40, 20, 120, 28, "PULSE", function()
    IRCommand.invokeAction("lua_widgets.pulse")
end)
IRGui.bindAction(pulseButton, "lua_widgets.pulse")
IRTest.setPulseButton(pulseButton)

local hotkeyButton = IRGui.makeButton(20, 430, 180, 28, "HOTKEY BUTTON")
local hotkeyCheckbox = IRGui.makeCheckbox(20, 464, 180, 28, "HOTKEY CHECK", false)
local hotkeySlider = IRGui.makeSlider(20, 498, 180, 28, "HOTKEY SLIDER", 0, 10, 5, IRText.Size.SMALL, {
    default = 5,
    step = 1,
})
IRGui.setHotkey(hotkeyButton, { key = IRInput.Key.B, mods = IRInput.Modifier.ALT, hint = "B" })
IRGui.setHotkey(hotkeyCheckbox, { key = IRInput.Key.C, mods = IRInput.Modifier.ALT, hint = "C" })
IRGui.setHotkey(hotkeySlider, { key = IRInput.Key.S, mods = IRInput.Modifier.ALT, hint = "S" })

IRCommand.registerSuite(IRCommand.Suite.PRESENTATION)
local portraitRegion = IRGui.makeHitRegion(50, 370, 180, 260, { zOrder = -1 })
IRGui.setHelp(onClickButton, "Click to count a press in a Lua callback.")
IRGui.setHelp(pollButton, "Click to register a press that a Lua system polls.")
IRGui.setHelp(pairedSlider, "Drag to change the value shown in the number field.")
IRGui.setHelp(pairedField, "Edit the number to adjust the paired slider.")
IRGui.setHelp(portraitRegion, "Preview the selected cube through a separate camera.")
IRGui.setHelp(retargetButton, "Switch the portrait camera to the second cube.")
IRGui.setHelp(rowRegion, "Hover to see the > marker. Click the row to run its Lua callback.")
IRGui.setHelp(scrollRegion, "Scroll here to page through the twelve rows.")
IRGui.setHelp(undoSlider, "Drag to change a value that you can undo and redo.")
IRGui.setHelp(dropdown, "Open the menu to choose one of twenty options.")
IRGui.setHelp(longDropdown, "Open the upward menu to browse forty effects.")
IRGui.setHelp(longList, "Scroll through sixty rows and click one to select it.")
IRGui.setHelp(pulseButton, "Run the Lua action that counts one pulse.")
IRGui.setHelp(hotkeyButton, "Activate this button to record a click.")
IRGui.setHelp(hotkeyCheckbox, "Toggle the checkbox on or off.")
IRGui.setHelp(hotkeySlider, "Adjust this slider in steps of one.")
IRGui.setSceneHelp("The two voxel cubes are subjects for the portrait camera.")

-- Hand-off fixture (--hand-off-fixture button|auto; absent, nothing below runs).
-- HAND OFF hands this process to a GUI-test take of the same demo and resumes
-- when it exits. The markers print the render frame and engine tick: equal
-- across a pair, the loop did not iterate while handed off.
local handOffMode = IRTest.handOffFixture()
if handOffMode ~= "off" then
    local frames = 0
    local function markers(phase)
        return "LUA_WIDGETS HANDOFF " .. phase .. " frame=" .. frames .. " tick=" .. IRTest.engineTick()
    end
    local function handOff()
        print(markers("before"))
        local r = IREngine.handOff{ argv = { "IRLuaWidgetsDemo", "--auto-screenshot", "3" } }
        print(markers("resumed") .. " ok=" .. tostring(r.ok) .. " supported=" .. tostring(r.supported) ..
              " exit=" .. tostring(r.exitCode) .. " verdict=" .. tostring(r.verdict) ..
              " error=" .. tostring(r.error))
        return r
    end
    IRGui.makeButton(260, 620, 240, 80, "HAND OFF", function() handOff() end)

    local C_HandOffClock = IRComponent.register("LuaWidgetsHandOffClock", { n = 0 })
    IREntity.singleton(C_HandOffClock)
    IRSystem.appendSystem(IRTime.RENDER, IRSystem.registerSystem({
        name = "LuaWidgetsHandOffFrames",
        components = { C_HandOffClock },
        tick = function() frames = frames + 1 end,
    }))
    if handOffMode == "auto" then
        local ticks, resumedAt = 0, nil
        IRSystem.appendSystem(IRTime.INPUT, IRSystem.registerSystem({
            name = "LuaWidgetsHandOffAuto",
            components = { C_HandOffClock },
            tick = function()
                ticks = ticks + 1
                if ticks == 30 then
                    handOff()
                    resumedAt = ticks
                elseif resumedAt ~= nil and ticks == resumedAt + 30 then
                    print(markers("closing"))
                    IRTest.closeWindow()
                end
            end,
        }))
    end
end

-- File-dialog fixture (--file-dialog-fixture button|auto; absent, nothing below
-- runs). OPEN FILES / OPEN FOLDER show the native open panel and print what
-- came back, then read each pick through IRFile: a picked file's byte count, a
-- picked folder's entry count. Equal frame / tick readings across the
-- before / closed pair show the loop did not iterate while the panel was open.
-- A drag onto the window prints the same read-back per dropped path.
local fileDialogMode = IRTest.fileDialogFixture()
if fileDialogMode ~= "off" then
    local statusNames = {}
    for name, value in pairs(IRDialog.Status) do
        statusNames[value] = name
    end
    local frames = 0
    local function markers(phase)
        return "LUA_WIDGETS FILEDIALOG " .. phase .. " frame=" .. frames .. " tick=" .. IRTest.engineTick()
    end
    local function open(mode, title, filters)
        print(markers("before"))
        local r = IRDialog.open{ mode = mode, title = title, filters = filters }
        print(markers("closed") .. " status=" .. statusNames[r.status] .. " paths=" .. #r.paths ..
              " error=" .. tostring(r.error))
        for i, path in ipairs(r.paths) do
            if mode == IRDialog.Mode.OPEN_FOLDER then
                local entries = IRFile.list(path)
                print("LUA_WIDGETS FILEDIALOG path[" .. i .. "]=" .. path ..
                      " entries=" .. (entries and #entries or "unreadable"))
            else
                local text = IRFile.readText(path)
                print("LUA_WIDGETS FILEDIALOG path[" .. i .. "]=" .. path ..
                      " bytes=" .. (text and #text or "unreadable"))
            end
        end
        return r
    end
    local function openFiles()
        return open(IRDialog.Mode.OPEN_FILES, "Choose files", {
            { name = "Images", extensions = { "png", "jpg", "jpeg" } },
            { name = "All files", extensions = { "*" } },
        })
    end
    IRGui.makeButton(520, 620, 240, 36, "OPEN FILES", function() openFiles() end)
    IRGui.makeButton(520, 664, 240, 36, "OPEN FOLDER", function()
        open(IRDialog.Mode.OPEN_FOLDER, "Choose a folder")
    end)

    local C_FileDialogClock = IRComponent.register("LuaWidgetsFileDialogClock", { n = 0 })
    IREntity.singleton(C_FileDialogClock)
    IRSystem.appendSystem(IRTime.RENDER, IRSystem.registerSystem({
        name = "LuaWidgetsFileDialogFrames",
        components = { C_FileDialogClock },
        tick = function()
            frames = frames + 1
            -- A file or folder dragged onto the window reads back like a pick.
            for _, drop in ipairs(IRInput.droppedFiles()) do
                for i, path in ipairs(drop.paths) do
                    local entries = IRFile.list(path)
                    local text = entries == nil and IRFile.readText(path) or nil
                    print(string.format("LUA_WIDGETS FILEDROP x=%.0f y=%.0f path[%d]=%s %s",
                        drop.x, drop.y, i, path,
                        entries and ("entries=" .. #entries)
                            or ("bytes=" .. (text and #text or "unreadable"))))
                end
            end
        end,
    }))
    if fileDialogMode == "auto" then
        local ticks, closedAt = 0, nil
        IRSystem.appendSystem(IRTime.INPUT, IRSystem.registerSystem({
            name = "LuaWidgetsFileDialogAuto",
            components = { C_FileDialogClock },
            tick = function()
                ticks = ticks + 1
                if ticks == 30 then
                    openFiles()
                    closedAt = ticks
                elseif closedAt ~= nil and ticks == closedAt + 30 then
                    print(markers("closing"))
                    IRTest.closeWindow()
                end
            end,
        }))
    end
end
