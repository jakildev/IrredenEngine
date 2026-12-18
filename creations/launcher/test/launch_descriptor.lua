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

-- Fallback: no descriptor, or one that is not fresh, keeps today's model.
local baseline = Options.new(source, {}, {}, {})
for _, case in ipairs({{nil, "scan:none"}, {{status="stale"}, "scan:stale"}}) do
    model = Options.new(source, {}, {}, {}, nil, nil, case[1])
    assert(model.optionSource == case[2], model.optionSource)
    assert(shape(model.target) == shape(baseline.target), shape(model.target))
    assert(shape(model.global) == shape(baseline.global), shape(model.global))
end
assert(find(baseline.target, "--from-source") and find(baseline.global, "--config-preset"))

print("PASS")
