package.path = "creations/launcher/scripts/?.lua;" .. package.path
local Project, Options = require("project"), require("options")
local dir = "creations/demo"
local docs = {"docs/guide.md", dir .. "/README.md"}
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
    [dir .. "/launcher.assets"] = "# selected links\nassets/yes.vxs\n../outside.png\n",
}
IRLauncher = {
    OptionType = {FLAG=0, INT=1, FLOAT=2, STRING=3, OPTIONAL_INT=4, FLOAT_LIST=5, ENUM=6},
    engineOptions = {
        {name="--window-mode", type=6, choices={"normal", "background", "hidden"}},
        {name="--auto-screenshot", type=4, bare=17}, {name="--config-preset", type=3},
        {name="--auto-profile", type=4, bare=300}, {name="--engine-extra", type=0},
    },
    projectFiles = function()
        return {dir.."/one/CMakeLists.txt", dir.."/one/main.cpp", dir.."/two/CMakeLists.txt",
            dir.."/two/main.cpp", dir.."/settings.lua", dir.."/README.md", dir.."/scripts/start.lua"}
    end,
    readProjectText = function(path) return text[path] end,
}
local errors = {}
local p = Project.load({dir=dir, root=".", manifest={docs=docs}}, {entries={
    {path="assets/yes.vxs", kind="voxel_set"}, {path="assets/no.vxs", kind="voxel_set"},
    {path="creations/other/data/file.png", kind="png"},
}}, function(e) errors[#errors+1]=e end)
assert(#errors == 1)
assert(Project.kind("demo/configs/wide.lua") == "config")
local files = Project.forTarget(p, "IRFirst")
assert(files[1].name == "README.md")
local kinds = {}
for _, file in ipairs(files) do
    assert(not file.path:find("/two/") and not file.path:find("no.vxs") and not file.path:find("other"))
    kinds[file.kind] = (kinds[file.kind] or 0)+1
end
assert(kinds.docs == 2 and kinds.config == 1 and kinds.voxel_set == 1 and kinds.scripts == 1)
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
    p.files[#p.files+1] = {path=path, name=path, kind=Project.kind(path)}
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
print("PASS project ownership, scoped menus, option overrides and typed argv")
