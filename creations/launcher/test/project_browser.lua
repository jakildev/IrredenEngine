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
print("PASS project ownership, file groups, target discovery and typed argv")
