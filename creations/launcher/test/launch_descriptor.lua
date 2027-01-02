-- Options.new takes its option groups from a fresh launch descriptor and
-- falls back to the source scan plus IRLauncher.engineOptions otherwise.
package.path = "creations/launcher/scripts/?.lua;" .. package.path
local Options = require("options")

IRLauncher = {
    isInteger = function(v) return v:match("^%-?%d+$") and math.abs(tonumber(v)) < 2147483648 end,
    isFloat = function(v) return tonumber(v) ~= nil end,
    OptionType = {FLAG=0, INT=1, FLOAT=2, STRING=3, OPTIONAL_INT=4, FLOAT_LIST=5, ENUM=6},
    engineOptions = {
        {name="--window-mode", type=6, choices={"normal", "background", "hidden", "offscreen"}},
        {name="--auto-screenshot", type=4, bare=10}, {name="--config-preset", type=3},
        {name="--auto-profile", type=4, bare=300},
    },
}

local function find(group, name)
    for _, opt in ipairs(group) do
        if opt.name == name then return opt end
    end
end

local function shape(group)
    local rows = {}
    for i, opt in ipairs(group) do rows[i] = opt.name .. ":" .. opt.kind end
    return table.concat(rows, "|")
end

local function descriptor(rows)
    local options = {
        {name="--help", alias="-h", type="flag", scope="builtin", help="Help", default=false},
        {name="--describe-args", type="flag", scope="builtin", help="Describe", default=false},
        {name="--auto-screenshot", type="optional_int", scope="engine", help="Shot", bareDefault=10},
        {name="--window-mode", type="enum", scope="engine", help="Mode", default="normal",
            choices={"normal", "background", "hidden", "offscreen"}},
    }
    for _, row in ipairs(rows) do options[#options+1] = row end
    return {status="fresh", options=options}
end

-- Positive fire: the descriptor supplies a target option the source never names.
local source = 'args.flag("--from-source", "Scanned");'
local fresh = descriptor({
    {name="--shared-zoom", type="float", scope="target", help="Zoom", default=4},
    {name="--sweep", type="float_list", scope="target", help="Sweep", count=3, default={0, 0, 0}},
})
local model = Options.new("", {}, {}, {}, nil, nil, fresh)
assert(model.optionSource == "descriptor")
local zoom = find(model.target, "--shared-zoom")
assert(zoom and zoom.kind == "number" and zoom.help == "Zoom")
assert(find(model.target, "--sweep").kind == "numbers" and find(model.target, "--sweep").count == 3)
local mode = find(model.global, "--window-mode")
assert(mode and mode.kind == "enumValue" and #mode.choices == 4 and mode.choices[4] == "offscreen")
assert(find(model.global, "--auto-screenshot").bare == 10)
assert(not find(model.global, "--config-preset"), "engineOptions must not be consulted")
for _, group in ipairs({model.target, model.global}) do
    assert(not find(group, "--help") and not find(group, "--describe-args"))
end
model = Options.new(source, {}, {}, {}, nil, nil, fresh)
assert(not find(model.target, "--from-source"), "the source scan must not be consulted")

-- Shadowing: a target re-declaration of --auto-profile is a target flag.
model = Options.new("", {}, {}, {}, nil, nil, descriptor({
    {name="--auto-profile", type="flag", scope="target", help="Profile", default=false, shadows=true},
}))
assert(find(model.target, "--auto-profile").kind == "flag")
assert(not find(model.global, "--auto-profile"))

-- A status line is whole facts of the row it is true of, never the CLI help.
local function facts(opts, name, engine)
    return Options.facts(find(engine and opts.global or opts.target, name), engine)
end
local scaleHelp = "Scaling scene: events-all (every collider listens) | maintenance"
local scanned = Options.new('args.enumValue("--scale-mode", "' .. scaleHelp .. ' " "| more", names, "");'
    .. 'args.integer("--plain", "An option with no fact", 1);', {}, {}, {})
local described = Options.new("", {}, {}, {}, nil, nil, descriptor({
    {name="--scale-mode", type="enum", scope="target", help=scaleHelp, default="events-all",
        choices={"events-all", "maintenance"}},
    {name="--plain", type="int", scope="target", help="An option with no fact", default=1},
}))
for _, opts in ipairs({scanned, described}) do
    assert(#facts(opts, "--scale-mode", false) > 0 and #facts(opts, "--window-mode", true) > 0)
    assert(#facts(opts, "--plain", false) == 0 and #facts(opts, "--auto-screenshot", true) == 0)
end
model = Options.new("", {}, {}, {}, nil, nil, descriptor({
    {name="--scale-mode", type="float", scope="target", help="Sprite scale", default=1},
    {name="--window-mode", type="string", scope="target", help="Pane", default="", shadows=true},
}))
assert(#facts(model, "--scale-mode", false) == 0, "another target's --scale-mode")
assert(#facts(model, "--window-mode", false) == 0, "a target's own --window-mode")

-- Fallback: no descriptor, or one that is not fresh, keeps today's model.
local baseline = Options.new(source, {}, {}, {})
for _, case in ipairs({{nil, "scan:none"}, {{status="stale"}, "scan:stale"}}) do
    model = Options.new(source, {}, {}, {}, nil, nil, case[1])
    assert(model.optionSource == case[2], model.optionSource)
    assert(shape(model.target) == shape(baseline.target), shape(model.target))
    assert(shape(model.global) == shape(baseline.global), shape(model.global))
end
assert(find(baseline.target, "--from-source") and find(baseline.global, "--config-preset"))

-- Lifecycle: a build and rescan hand the details panel a new target table
-- under the same model key; a changed descriptor status or executable mtime
-- rebuilds the cached model, and the rebuilt one keeps the saved overrides.
local saved = {}
IRSave = {
    get = function(_, key) return saved[key] end,
    set = function(_, key, value) saved[key] = value end,
    remove = function(_, key) saved[key] = nil; return true end,
    save = function() return true end,
}
local models, builds = {}, 0
local function show(target)
    return Options.cached(models, "demo|IRDemo|", target, function()
        builds = builds + 1
        return Options.new(source, {}, {}, {}, "store", "demo|IRDemo|", target.launchOptions)
    end)
end
local unbuilt = {mtime=0, launchOptions={status="missing"}}
model = show(unbuilt)
assert(model.optionSource == "scan:missing" and builds == 1)
assert(select(2, show({mtime=0, launchOptions={status="missing"}})) == false and builds == 1)
model.byName["--window-mode"].value = "hidden"
assert(Options.save(model))
local built = {mtime=100, launchOptions=fresh}
model = show(built)
assert(builds == 2 and model.optionSource == "descriptor", model.optionSource)
assert(find(model.target, "--shared-zoom") and not find(model.target, "--from-source"))
assert(model.byName["--window-mode"].value == "hidden", "saved overrides survive the rebuild")
assert(show(built) == model and builds == 2)
model = show({mtime=100, launchOptions={status="stale"}})
assert(builds == 3 and model.optionSource == "scan:stale")
model = show({mtime=200, launchOptions=descriptor({
    {name="--grid", type="int", scope="target", help="Grid", default=8},
})})
assert(builds == 4 and find(model.target, "--grid") and not find(model.target, "--shared-zoom"))
assert(show({mtime=300, launchOptions=fresh}).descriptorIdentity == "fresh@300" and builds == 5)

print("PASS")
