package.path = "creations/launcher/scripts/?.lua;" .. package.path
local Project, Options = require("project"), require("options")
local dir = "creations/demo"
local source = [[
    // args.flag("--obsolete", "unused");
    args.enumValue("--mode", "View (scene)", {"day", "night"}, "night");
    constexpr auto kWire = "--wire";
    args.flag(kWire, "Show edges");
    args.numbers("--point", "Mouse position", 2);
    args.string("--title", "Title", "");
]]
local text = {
    [dir .. "/one/CMakeLists.txt"] = "add_executable(IRFirst main.cpp)",
    [dir .. "/two/CMakeLists.txt"] = "add_executable(IRSecond main.cpp)",
    [dir .. "/one/main.cpp"] = source,
    [dir .. "/two/main.cpp"] = 'args.flag("--other", "Other")',
    [dir .. "/launcher.targets"] = "# helper targets\n\nIRSecond two one/main.cpp gone_args.hpp\nIRLost absent\n",
}
-- The details_build GUI session covers the real IRArgs numeric converters.
IRLauncher = {
    isInteger = function(v) return v:match("^%-?%d+$") and math.abs(tonumber(v)) < 2147483648 end,
    isFloat = function(v) return tonumber(v) ~= nil end,
    OptionType = {FLAG=0, INT=1, FLOAT=2, STRING=3, OPTIONAL_INT=4, FLOAT_LIST=5, ENUM=6},
    engineOptions = {
        {name="--window-mode", type=6, choices={"normal", "background", "hidden"}},
        {name="--auto-screenshot", type=4, bare=17}, {name="--config-preset", type=3},
        {name="--auto-profile", type=4, bare=300}, {name="--engine-extra", type=0},
    },
    readProjectText = function(path) return text[path] end,
}
-- `odd.lua` has a kind its extension would not give it.
local function owned(name, kind) return {path=dir.."/"..name, name=name, kind=kind, origin="owned", linked=false} end
local function link(path, kind, origin) return {path=path, name=path, kind=kind, origin=origin, linked=true} end
local calls, inventory = {}, {
    files = {
        owned("README.md", "docs"), owned("odd.lua", "data"), owned("one/CMakeLists.txt", "source"),
        owned("one/main.cpp", "source"), owned("scripts/start.lua", "scripts"), owned("settings.lua", "config"),
        owned("two/CMakeLists.txt", "source"), owned("two/main.cpp", "source"),
        link("assets/yes.vxs", "voxel_set", "shared"), link("docs/guide.md", "docs", "doc"),
        link("notes/plain.csv", "data", "shared"),
    },
    issues = {
        {path="assets/missing.vxs", message="shared[2] names no file in this worktree root"},
        {path="../outside.png", message="shared[3]: leaves the root"},
    },
}
IRCatalog = {inventory = function(options)
    calls[#calls+1] = options
    return inventory
end}
local errors = {}
local function log(e) errors[#errors+1] = e end
local index = {entries={
    {path="assets/yes.vxs", kind="voxel_set", fields={mode="solid"}, parts={"body"}},
    {path="assets/no.vxs", kind="voxel_set", fields={}, parts={}},
    {path="creations/other/data/file.png", kind="png", fields={}, parts={}},
}}
local creation = {dir=dir, root=".claude/worktrees/wt", manifest={}}
local p = Project.load(creation, index, log)
assert(#calls == 1 and calls[1].root == ".claude/worktrees/wt" and calls[1].dir == dir)
assert(Project.load(creation, index, log) == p and #calls == 1)
local function logged(text)
    local count = 0
    for _, line in ipairs(errors) do count = count + (line:find(text, 1, true) and 1 or 0) end
    return count
end
assert(logged("assets/missing.vxs") == 1 and logged("names no file in this worktree root") == 1)
assert(logged("../outside.png") == 1 and logged("leaves the root") == 1)
assert(logged("gone_args.hpp") == 1 and logged("IRLost absent") == 1 and #errors == 4)
local byPath = {}
for _, file in ipairs(p.files) do byPath[file.path] = file end
assert(#p.files == #inventory.files and not byPath["assets/no.vxs"])
assert(byPath[dir.."/odd.lua"].kind == "data" and byPath[dir.."/odd.lua"].name == "odd.lua")
local voxels, plain = byPath["assets/yes.vxs"], byPath["notes/plain.csv"]
assert(voxels.linked and voxels.fields.mode == "solid" and voxels.parts[1] == "body")
assert(plain.linked and plain.kind == "data" and not next(plain.fields) and #plain.parts == 0)
assert(p.locations.IRSecond == dir.."/two" and not p.locations.IRLost)
assert(p.declarations.IRSecond[dir.."/one/main.cpp"] and not p.declarations.IRSecond[dir.."/gone_args.hpp"])

-- A launcher.targets row alone places a target that no CMakeLists declares.
text[dir.."/two/CMakeLists.txt"] = "irreden_demo(IRSecond)"
local helper = Project.load({dir=dir, root="."}, index, function() end)
assert(helper.locations.IRSecond == dir.."/two" and helper.locations.IRFirst == dir.."/one")

-- A root or directory that vanished since the scan raises.
local failures, listInventory = {}, IRCatalog.inventory
IRCatalog.inventory = function() error("not a live worktree root") end
local vanished = Project.load({dir=dir, root="gone"}, index, function(e) failures[#failures+1] = e end)
assert(#vanished.files == 0 and #failures == 1 and failures[1]:find("not a live worktree root", 1, true))
assert(not next(vanished.locations))
IRCatalog.inventory = listInventory

local files = Project.forTarget(p, "IRFirst")
assert(files[1].name == "README.md")
local kinds = {}
for _, file in ipairs(files) do
    assert(not file.path:find("/two/") and not file.path:find("no.vxs") and not file.path:find("other"))
    kinds[file.kind] = (kinds[file.kind] or 0)+1
end
assert(kinds.docs == 2 and kinds.config == 1 and kinds.voxel_set == 1 and kinds.scripts == 1 and kinds.data == 2)
local model = Options.new(Project.sources(p,"IRFirst",dir), {"--wire","--mode","night","--custom","demo"})
local m = model.byName
assert(#model.target == 5 and not m["--other"] and not m["--obsolete"])
assert(m["--mode"].choices[2] == "night" and m["--wire"].value)
local function args() return table.concat(assert(Options.argv(model,"normal")), "|") end
assert(args() == "--wire|--mode|night|--custom|demo|--window-mode|normal")
m["--wire"].value, m["--mode"].value = false,"day"
m["--point"].value, m["--title"].value = "-1 2","Two words"
m["--window-mode"].value = "background"
assert(args() == "--custom|demo|--mode|day|--point|-1|2|--title|Two words|--window-mode|background")
m["--point"].value = "9"
assert(not Options.argv(model, "normal"))
local function file(path, content)
    path = dir .. "/" .. path
    p.files[#p.files+1] = {path=path, name=path}
    text[path] = content
end
file("one/configs/wide.lua", "-- sample\nconfig = { width = 1000 }")
file("one/configs/block.prefab.lua", "prefab = {}")
file("one/configs/helper.lua", "-- config = {}")
file("two/configs/night.lua", "config = {}")
file("one/scripts/presets/tiny.lua", "config = {}")
file("one/main.lua", 'local modes = IREnum.register("SceneState", {"FOREST", "TOWN"})')
local suggestions = Project.suggestions(p, "IRFirst", dir)
assert(table.concat(suggestions["--config-preset"], "|") == "configs/wide.lua|scripts/presets/tiny.lua")
assert(suggestions["--load-prefab"][1] == "configs/block.prefab.lua")
assert(suggestions["--scene"][2] == "TOWN")
local declarations = [[
    args.string("--scene", "Select scene", "");
    args.optionalInt("--auto-profile", "Custom count", 50);
]]
local presets = {{args={"--config-preset", "configs/wide.lua"}}, {args={"--config-preset", "extra.lua"}}}
model = Options.new(declarations, {"--auto-screenshot", "--scene", "TOWN"}, suggestions, presets)
m = model.byName
assert(m["--engine-extra"].kind == "flag" and #model.global == 4)
assert(m["--auto-profile"].bare == 50 and m["--scene"].selected == 3)
local shot, config = m["--auto-screenshot"], m["--config-preset"]
assert(shot.items[shot.selected] == "Default (17 frames)")
assert(#config.items == 5 and config.values[4] == "extra.lua")
assert(args() == "--auto-screenshot|--scene|TOWN|--window-mode|normal")
Options.select(shot, 1)
Options.select(config, 2)
assert(args() == "--scene|TOWN|--config-preset|configs/wide.lua|--window-mode|normal")
Options.select(shot, 3)
assert(shot.value == "1" and args():find("--auto-screenshot|1", 1, true))
assert(Options.select(shot, shot.customIndex))
shot.value = "oops"
assert(not Options.argv(model, "normal"))
shot.value = "37"
assert(args():find("--auto-screenshot|37", 1, true))
assert(Options.select(shot, 2))
assert(Options.select(shot, shot.customIndex) and shot.value == "37")
assert(Options.select(config, config.customIndex))
config.value = "folder with spaces/test.lua"
assert(args():find("--config-preset|folder with spaces/test.lua", 1, true))
local inline = {"--config-preset=outside.lua", "--auto-screenshot=40"}
model = Options.new("", inline, {}, {{args=inline}})
local cfg = model.byName["--config-preset"]
assert(cfg.value == "outside.lua" and cfg.selected == 2)
assert(args() == "--config-preset=outside.lua|--auto-screenshot=40|--window-mode|normal")
Options.select(cfg, 1)
Options.select(model.byName["--auto-screenshot"], 2)
assert(args() == "--auto-screenshot|--window-mode|normal")
local store = {}
IRSave = {
    get = function(_, key) return store[key] end,
    set = function(_, key, value) store[key] = value end,
    remove = function(_, key) store[key] = nil end,
    save = function() return true end,
}
local typed = source .. [[
    args.integer("--count", "Count", 0);
    args.number("--scale", "Scale", 1);
]]
local function saved(key)
    return Options.new(typed, {"--wire"}, {}, {}, "test", key)
end
model = saved("first")
m = model.byName
m["--count"].value = "1.2"
assert(Options.problem(model):find("whole number") and not Options.argv(model, "normal"))
m["--count"].value = "-3"
m["--scale"].value = "2x"
assert(Options.problem(model):find("finite number"))
m["--scale"].value = "1e-2"
for _, value in ipairs({"1,", ",1", "1, ,2", "1 2 3", "1 x"}) do
    m["--point"].value = value
    assert(Options.problem(model))
end
m["--point"].value = "-2, 1.5"
m["--mode"].value = "stale"
assert(Options.problem(model):find("listed"))
m["--title"].value, m["--wire"].value = "Draft with spaces", false
Options.select(m["--window-mode"], 3)
shot = m["--auto-screenshot"]
Options.select(shot, shot.customIndex)
for _, bad in ipairs({"", "0", "-5", "auto", "oops"}) do
    shot.value = bad
    assert(Options.validate(shot))
end
assert(Options.save(model))
assert(saved("second").byName["--wire"].value)
model = saved("first")
m = model.byName
assert(not m["--wire"].value and m["--title"].value == "Draft with spaces")
assert(m["--window-mode"].value == "background")
assert(m["--mode"].items[m["--mode"].selected]:find("Invalid"))
Options.select(m["--mode"], 2)
local reason, global = Options.problem(model)
assert(global and reason:find("whole number") and not Options.argv(model, "normal"))
shot = m["--auto-screenshot"]
assert(shot.selected == shot.customIndex and shot.value == "oops")
shot.value = "10"
assert(Options.save(model))
model = saved("first")
shot = model.byName["--auto-screenshot"]
assert(shot.selected == shot.customIndex and args():find("--auto-screenshot|10", 1, true))
assert(args():find("--point|-2|1.5", 1, true))
local stale = Options.new(source, {"--mode=removed"})
assert(not Options.argv(stale, "normal"))
local changed = Options.new('args.flag("--title","")', {}, {}, {}, "test", "first")
assert(changed.byName["--title"].value == false)
print("PASS project ownership, menus, validation, saved drafts and typed argv")
