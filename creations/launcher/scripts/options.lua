-- Read literal IRArgs registrations without starting a target. Keep the
-- original argv (including positionals and unknown options) until edited.
local M = {}
local types = {flag=true, enumValue=true, number=true, numbers=true,
    integer=true, optionalInt=true, string=true}

local function parse(source)
    local result = {}
    source = source:gsub("/%*.-%*/", ""):gsub("//[^\n]*", "")
    -- Mask punctuation in quoted help strings for balanced call matching.
    source = source:gsub('\\"', "'"):gsub('"[^"]*"', function(text)
        return (text:gsub("[(){}]", " "))
    end)
    local constants = {}
    for key, value in source:gmatch('([%w_]+)%s*=%s*"(%-%-[%w_%-]+)"') do
        constants[key] = value
    end
    for kind, body in source:gmatch("%.([%a]+)%s*(%b())") do
        local name = body:match('^%(%s*"(%-%-[%w_%-]+)"')
        name = name or constants[body:match("^%(%s*([%w_]+)%s*,")]
        if name and types[kind] then
            local choices
            if kind == "enumValue" then
                choices = {}
                for value in (body:match("%b{}") or ""):gmatch('"([^"]+)"') do
                    choices[#choices+1] = value
                end
                if #choices == 0 then kind, choices = "string", nil end
            end
            local count = kind == "numbers" and tonumber(body:match(",%s*(%d+)%s*[,)]"))
            local help = body:match('^[^,]*,%s*"([^"]*)"')
            local bare = kind == "optionalInt" and tonumber(body:match(",%s*(%-?%d+)%s*[,)]"))
            result[#result+1] = {name=name, kind=kind, choices=choices, count=count, help=help, bare=bare}
        end
    end
    return result
end

-- Only presentation hints live here. Parse type, accepted enums and the
-- meaning of a bare switch come from IRArgs, including target overrides.
local hints = {
    ["--window-mode"] = {label="Window mode"},
    ["--config-preset"] = {label="Config preset", default="Project config"},
    ["--auto-screenshot"] = {label="Screenshot warmup", frames=true, values={1, 5, 10, 30, 60}},
    ["--auto-record"] = {label="Record video", frames=true, values={60, 180, 300, 600}},
    ["--auto-profile"] = {label="Profile run", frames=true, values={60, 180, 300, 600}},
    ["--auto-record-realtime"] = {label="Record in real time"},
    ["--exit-after-frames"] = {label="Exit after", default="Off", frames=true, values={60, 180, 300, 600}},
    ["--frames"] = {label="Run length", frames=true, values={30, 60, 120, 300, 600}},
    ["--worker-threads"] = {values={-1, 0, 1, 2, 4, 8}, names={["-1"]="Automatic", ["0"]="Serial"}},
    ["--base-subdivisions"] = {values={1, 2, 4, 8}},
}

local function splitFlag(token)
    local name, value = token:match("^(%-%-[%w_%-]+)=(.*)$")
    if name then return name, value end
    return token:match("^%-%-[%w_%-]+$")
end

local function buildMenu(opt, suggestions, presets)
    local hint = hints[opt.name] or {}
    opt.label = hint.label or opt.name:sub(3):gsub("-", " "):gsub("^%l", string.upper)
    if opt.kind == "flag" or opt.kind == "numbers" then return end
    local items, values, seen = {}, {}, {}
    local function display(v)
        if hint.frames then return v .. (v == "1" and " frame" or " frames") end
        if hint.names then return hint.names[v] or v end
        if opt.name == "--config-preset" then return v:match("([^/]+)%.lua$") or v end
        return v
    end
    local function add(v, label)
        v = tostring(v)
        if seen[v] then return end
        seen[v] = true
        items[#items+1], values[#values+1] = label or display(v), v
        if opt.value == v then opt.selected = #items end
    end
    local switch = opt.kind == "optionalInt"
    add("", switch and "Off" or hint.default or "Default")
    if opt.choices then
        for _, v in ipairs(opt.choices) do add(v, v) end
    else
        if switch then
            add("auto", opt.bare and ("Default (" .. display(tostring(opt.bare)) .. ")") or "Default")
        end
        for _, v in ipairs(hint.values or {}) do add(v) end
        for _, v in ipairs(suggestions[opt.name] or {}) do add(v) end
        for _, preset in ipairs(presets) do
            for i, token in ipairs(preset.args) do
                local name, inline = splitFlag(token)
                local value = inline or preset.args[i+1]
                if name == opt.name and value and not value:match("^%-%-") then add(value) end
            end
        end
        if #items == 1 and opt.name ~= "--config-preset" then return end
        opt.customIndex = #items + 1
        items[opt.customIndex] = opt.name == "--config-preset" and "Custom path" or "Custom"
        if not opt.selected then
            opt.selected, opt.custom = opt.customIndex, opt.value
        end
    end
    opt.items, opt.values, opt.selected = items, values, opt.selected or 1
end

function M.select(opt, index)
    if index <= 0 or index == opt.selected then return false end
    local wasCustom = opt.selected == opt.customIndex
    if wasCustom then opt.custom = opt.value end
    opt.selected = index
    local custom = index == opt.customIndex
    opt.value = custom and (opt.custom or "") or opt.values[index]
    return custom ~= wasCustom
end

function M.new(source, args, suggestions, presets)
    local model = { args = args, target = {}, global = {}, byName = {} }
    local function insert(group, spec)
        if model.byName[spec.name] then return end
        spec.value = ""
        if spec.kind == "flag" then spec.value = false end
        group[#group+1] = spec
        model.byName[spec.name] = spec
    end
    for _, spec in ipairs(parse(source)) do insert(model.target, spec) end
    local T = IRLauncher.OptionType
    local kinds = {[T.FLAG]="flag", [T.INT]="integer", [T.FLOAT]="number", [T.STRING]="string",
        [T.OPTIONAL_INT]="optionalInt", [T.FLOAT_LIST]="numbers", [T.ENUM]="enumValue"}
    for _, entry in ipairs(IRLauncher.engineOptions) do
        insert(model.global, {name=entry.name, kind=assert(kinds[entry.type]), choices=entry.choices,
            count=entry.count, help=entry.help, bare=entry.bare})
    end
    -- Keep frequently used presentation settings ahead of capture and tuning.
    local order = {["--window-mode"]=1, ["--config-preset"]=2, ["--auto-screenshot"]=3,
        ["--auto-record"]=4, ["--auto-record-realtime"]=5, ["--auto-profile"]=6}
    table.sort(model.global, function(a, b)
        local x, y = order[a.name] or 7, order[b.name] or 7
        if x == y then return a.name < b.name end
        return x < y
    end)
    for i, token in ipairs(args) do
        local name, inline = splitFlag(token)
        if name then
            local hasValue = inline or (args[i+1] and not args[i+1]:match("^%-%-"))
            insert(model.target, {name=name, kind=hasValue and "string" or "flag"})
            local opt = model.byName[name]
            opt.first, opt.last = i, i
            if opt.kind == "flag" then
                opt.value = true
            elseif inline then
                opt.value = inline
            elseif hasValue then
                opt.last = math.min(#args, i + (opt.count or 1))
                opt.value = table.concat(args, " ", i+1, opt.last)
            elseif opt.kind == "optionalInt" then
                opt.value = "auto"
            end
        end
    end
    for _, opt in pairs(model.byName) do
        opt.original = opt.value
        buildMenu(opt, suggestions or {}, presets or {})
    end
    return model
end

function M.argv(model, window)
    local skip, args = {}, {}
    local function append(value) args[#args+1] = value end
    local function emit(opt)
        local v = opt.value
        if v == "" or v == false then return end
        append(opt.name)
        if opt.kind == "flag" or (opt.kind == "optionalInt" and v == "auto") then return end
        if opt.kind == "numbers" then
            local n = 0
            for token in v:gmatch("[^%s,]+") do
                if not tonumber(token) then return "Expected numbers for " .. opt.name end
                n = n+1
                append(token)
            end
            if n == 0 or (opt.count and n ~= opt.count) then return "Check value count for " .. opt.name end
        else
            if (opt.kind == "integer" or opt.kind == "optionalInt") and not v:match("^%-?%d+$") then
                return "Expected integer for " .. opt.name
            end
            if opt.kind == "number" and not tonumber(v) then return "Expected number for " .. opt.name end
            if v:match("^%-%-") or v:find("%c") then return "Invalid value for " .. opt.name end
            append(v)
        end
    end
    for _, opt in pairs(model.byName) do
        if opt.first and opt.value ~= opt.original then
            for i = opt.first, opt.last do skip[i] = true end
        end
    end
    for i, token in ipairs(model.args) do
        if not skip[i] then append(token) end
    end
    for _, group in ipairs({model.target, model.global}) do
        for _, opt in ipairs(group) do
            if opt.value ~= opt.original then
                local err = emit(opt)
                if err then return nil, err end
            end
        end
    end
    if model.byName["--window-mode"].value == "" then
        append("--window-mode")
        append(window)
    end
    return args
end

return M
