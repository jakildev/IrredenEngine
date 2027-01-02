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

-- A fresh launch descriptor (IRCatalog target.launchOptions) is the build's
-- record of what the executable itself registered, so it replaces the source
-- scan and the in-process engine list. Builtin rows are never launch options.
local descriptorKinds = {flag="flag", int="integer", float="number", string="string",
    optional_int="optionalInt", float_list="numbers", enum="enumValue"}

local function fromDescriptor(options)
    local groups = {target={}, engine={}}
    for _, row in ipairs(options) do
        local group = groups[row.scope]
        if group then
            group[#group+1] = {name=row.name, kind=assert(descriptorKinds[row.type]), choices=row.choices,
                count=row.count, help=row.help, bare=row.bareDefault}
        end
    end
    return groups.target, groups.engine
end

-- The status line of a hovered option: whole facts, longest first. The CLI help
-- is written for `--help` and is never shown here. A target may register any
-- name, so a fact is given only to the row it is true of.
local WINDOW_FACTS = { "Window mode: whether the run's window shows and takes focus",
    "How the window opens", "Window visibility" }
local SCALE_FACTS = { "Scale mode: which collision workload the scene runs",
    "Collision workload" }

-- @p engine is true for a row the engine registered, false for a target's own.
function M.facts(opt, engine)
    if engine then return opt.name == "--window-mode" and WINDOW_FACTS or {} end
    local scaling = opt.name == "--scale-mode" and (opt.help or ""):find("^Scaling scene:")
    return scaling and SCALE_FACTS or {}
end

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
        if not opt.selected then add(opt.value, "Invalid - " .. opt.value) end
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

local minimum = {["--worker-threads"]=-1, ["--base-subdivisions"]=1, ["--exit-after-frames"]=0}

-- Empty standard fields inherit the target default. Selecting Custom is
-- an explicit request for a value, even while the text is incomplete.
function M.validate(opt)
    local v, kind = opt.value, opt.kind
    if kind == "flag" then return end
    local custom = opt.customIndex and opt.selected == opt.customIndex
    if v == "" then
        if custom and kind == "optionalInt" then return "Enter a positive whole number" end
        if custom then return "Enter a value or choose a preset" end
        return
    end
    if v:find("%c") or v:match("^%-%-") then return "Enter a value without flags or control characters" end
    if opt.choices then
        for _, choice in ipairs(opt.choices) do
            if v == choice then return end
        end
        return "Choose a listed value"
    end
    if kind == "optionalInt" and v == "auto" and not custom then return end
    if kind == "integer" or kind == "optionalInt" then
        if not IRLauncher.isInteger(v) then
            if v:match("^%-?%d+$") then return "Outside the 32-bit integer range" end
            if kind == "optionalInt" then return "Enter a positive whole number" end
            return "Enter a whole number, such as 3"
        end
        local min = kind == "optionalInt" and 1 or minimum[opt.name]
        if min and tonumber(v) < min then return "Enter a whole number of at least " .. min end
    elseif kind == "number" then
        if not IRLauncher.isFloat(v) then return "Enter a finite number, such as 1.5" end
    elseif kind == "numbers" then
        local count = 0
        if v:match("^%s*,") or v:match(",%s*,") or v:match(",%s*$") then return "Fill in each number" end
        for token in v:gmatch("[^%s,]+") do
            count = count+1
            if not IRLauncher.isFloat(token) then return "Value " .. count .. " must be a finite number" end
        end
        if opt.count and count ~= opt.count then return "Enter exactly " .. opt.count .. " numbers" end
        if count == 0 then return "Enter numbers separated by spaces or commas" end
    end
end

function M.problem(model)
    for _, group in ipairs({model.target, model.global}) do
        for i, opt in ipairs(group) do
            local reason = M.validate(opt)
            if reason then return opt.name .. "   " .. reason, group == model.global, i end
        end
    end
end

-- IRSave lists are flat. Match overrides by declaration, never replay a
-- saved command line or apply a draft to a flag that changed type.
function M.save(model)
    if not model.store then return end
    local entries = {}
    for _, group in ipairs({model.target, model.global}) do
        for _, opt in ipairs(group) do
            local custom = opt.customIndex ~= nil and opt.selected == opt.customIndex
            if opt.value ~= opt.original or custom or opt.custom then
                local i = #entries
                entries[i+1], entries[i+2], entries[i+3] = opt.name, opt.kind, opt.value
                entries[i+4], entries[i+5] = custom, opt.custom or ""
            end
        end
    end
    if #entries > 0 then
        IRSave.set(model.store, model.key, entries)
    else
        IRSave.remove(model.store, model.key)
    end
    return IRSave.save(model.store)
end

local function restore(model)
    if not model.store then return end
    local entries = IRSave.get(model.store, model.key)
    if type(entries) ~= "table" then return end
    for i = 1, #entries-4, 5 do
        local opt, kind, value = model.byName[entries[i]], entries[i+1], entries[i+2]
        if opt and kind == opt.kind and type(value) == type(opt.original) then
            opt.value = value
            opt.restoreCustom = entries[i+3] == true
            if type(entries[i+4]) == "string" and entries[i+4] ~= "" then opt.custom = entries[i+4] end
        end
    end
end

function M.new(source, args, suggestions, presets, store, key, descriptor)
    local model = { args = args, target = {}, global = {}, byName = {} }
    local function insert(group, spec)
        if model.byName[spec.name] then return end
        spec.value = ""
        if spec.kind == "flag" then spec.value = false end
        group[#group+1] = spec
        model.byName[spec.name] = spec
    end
    local fresh = descriptor and descriptor.status == "fresh" and descriptor.options
    if fresh then
        model.optionSource = "descriptor"
        local target, engine = fromDescriptor(fresh)
        for _, spec in ipairs(target) do insert(model.target, spec) end
        for _, spec in ipairs(engine) do insert(model.global, spec) end
    else
        model.optionSource = "scan:" .. (descriptor and descriptor.status or "none")
        for _, spec in ipairs(parse(source)) do insert(model.target, spec) end
        local T = IRLauncher.OptionType
        local kinds = {[T.FLAG]="flag", [T.INT]="integer", [T.FLOAT]="number", [T.STRING]="string",
            [T.OPTIONAL_INT]="optionalInt", [T.FLOAT_LIST]="numbers", [T.ENUM]="enumValue"}
        for _, entry in ipairs(IRLauncher.engineOptions) do
            insert(model.global, {name=entry.name, kind=assert(kinds[entry.type]), choices=entry.choices,
                count=entry.count, help=entry.help, bare=entry.bare})
        end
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
    model.store, model.key = store, key
    for _, opt in pairs(model.byName) do opt.original = opt.value end
    restore(model)
    for _, opt in pairs(model.byName) do
        buildMenu(opt, suggestions or {}, presets or {})
        if opt.restoreCustom and opt.customIndex then opt.selected = opt.customIndex end
    end
    return model
end

-- A build and rescan can make a target's descriptor fresh, stale or rewritten
-- under an unchanged creation/target/preset key, so a cached model is reused
-- only while the descriptor status and executable mtime it was built from
-- still hold. A rebuilt model restores the overrides `save` already stored.
function M.cached(models, key, target, build)
    local descriptor = target.launchOptions
    local identity = (descriptor and descriptor.status or "none") .. "@" .. tostring(target.mtime or 0)
    local model = models[key]
    if model and model.descriptorIdentity == identity then return model, false end
    model = build()
    model.descriptorIdentity = identity
    models[key] = model
    return model, true
end

function M.argv(model, window)
    local problem = M.problem(model)
    if problem then return nil, problem end
    local skip, args = {}, {}
    local function append(value) args[#args+1] = value end
    local function emit(opt)
        local v = opt.value
        if v == "" or v == false then return end
        append(opt.name)
        if opt.kind == "flag" or (opt.kind == "optionalInt" and v == "auto") then return end
        if opt.kind == "numbers" then
            for token in v:gmatch("[^%s,]+") do append(token) end
        else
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
                emit(opt)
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
