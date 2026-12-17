-- Read literal IRArgs registrations without starting a target. Keep the
-- original argv (including positionals and unknown options) until edited.
local M = {}
local globals = {
    {"--window-mode", "enumValue", {"normal", "background", "hidden", "offscreen"}},
    {"--config-preset", "string"}, {"--auto-screenshot", "optionalInt"},
    {"--auto-record", "optionalInt"}, {"--auto-record-realtime", "flag"},
    {"--auto-profile", "optionalInt"}, {"--exit-after-frames", "integer"},
    {"--worker-threads", "integer"}, {"--base-subdivisions", "integer"},
    {"--subdivision-mode", "enumValue", {"none", "position", "position_only", "full"}},
}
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
            result[#result+1] = {name, kind, choices, count, help}
        end
    end
    return result
end

function M.new(source, args)
    local model = { args = args, target = {}, global = {}, byName = {} }
    local function insert(group, spec)
        local name, kind, choices, count = spec[1], spec[2], spec[3], spec[4]
        if model.byName[name] then return end
        local opt = {name = name, kind = kind, choices = choices, count = count, help = spec[5],
            value = "", label = name:sub(3):gsub("-", " ")}
        if kind == "flag" then opt.value = false end
        group[#group+1] = opt
        model.byName[name] = opt
    end
    for _, spec in ipairs(parse(source)) do insert(model.target, spec) end
    for _, spec in ipairs(globals) do insert(model.global, spec) end
    for i, name in ipairs(args) do
        if name:match("^%-%-[%w_%-]+$") then
            local hasValue = args[i+1] and not args[i+1]:match("^%-%-")
            insert(model.target, {name, hasValue and "string" or "flag"})
            local opt = model.byName[name]
            opt.first, opt.last = i, i
            if opt.kind == "flag" then
                opt.value = true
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
        if opt.choices then
            opt.items, opt.selected = {"Default"}, 1
            for _, choice in ipairs(opt.choices) do
                opt.items[#opt.items+1] = choice
                if choice == opt.value then opt.selected = #opt.items end
            end
        end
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
