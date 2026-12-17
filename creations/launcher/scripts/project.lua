-- A project owns its source tree up to the next manifest. Files outside
-- that tree must be linked individually by the project.
local M = {}
local types = {
    md = "docs", txt = "docs", rst = "docs", lua = "scripts", json = "config",
    toml = "config", ini = "config", yaml = "config", yml = "config",
    cpp = "source", hpp = "source", h = "source", c = "source",
    glsl = "source", metal = "source", py = "source", cmake = "source",
    vxs = "voxel_set", png = "png", wav = "data", mp3 = "data", ogg = "data",
    vox = "data", obj = "data", jpg = "data", jpeg = "data", mid = "data",
    csv = "data", irkv = "data",
}

function M.kind(path)
    local name = path:lower():match("[^/]+$")
    if not name or name == "claude.md" or name == "agents.md" or name:match("%.vxs%.json$") then return end
    if name == "cmakelists.txt" then return "source" end
    if name:match("%.prefab%.lua$") then return "prefab" end
    if name == "config.lua" or name == "settings.lua" or path:match("/presets/.*%.lua$") or path:match("/configs/.*%.lua$") then
        return "config"
    end
    return types[name:match("%.([%w]+)$")]
end

local function under(path, dir)
    return path:sub(1, #dir + 1) == dir .. "/"
end

function M.load(creation, index, log)
    if creation.project then return creation.project end
    local dir = creation.dir
    local project = { files = {}, locations = {}, sources = {}, declarations = {} }
    creation.project = project
    local indexed, seen = {}, {}
    for _, item in ipairs(index.entries) do indexed[item.path] = item end
    local function add(path, linked)
        if seen[path] then return end
        local item = indexed[path]
        local kind = M.kind(path)
        if not kind and not item then return end
        seen[path] = true
        local relative = under(path, dir) and path:sub(#dir + 2) or path
        local file = { path = path, name = relative, linked = linked,
            fields = item and item.fields or {}, parts = item and item.parts or {},
            kind = item and item.kind ~= "data" and item.kind or kind or "data" }
        project.files[#project.files + 1] = file
        if relative:match("CMakeLists%.txt$") then
            local cmake = (IRLauncher.readProjectText(path) or ""):gsub("#[^\n]*", "")
            for target in cmake:gmatch("add_executable%s*%(%s*([%w_]+)") do
                project.locations[target] = path:match("(.+)/")
            end
        end
    end
    for _, path in ipairs(creation.manifest.docs) do add(path, not under(path, dir)) end
    for _, path in ipairs(IRLauncher.projectFiles(dir)) do add(path, false) end
    -- Projects using CMake helpers can supply the source directory and
    -- shared parser files. Only paths already inventoried are eligible.
    local targets = IRLauncher.readProjectText(dir .. "/launcher.targets") or ""
    for line in targets:gmatch("[^\r\n]+") do
        local name, folder, sources = line:match("^%s*(IR%w+)%s+(%S+)%s*(.*)$")
        if name and seen[dir .. "/" .. folder .. "/CMakeLists.txt"] then
            project.locations[name] = dir .. "/" .. folder
            project.declarations[name] = {}
            for file in sources:gmatch("%S+") do
                if seen[dir .. "/" .. file] then
                    project.declarations[name][dir .. "/" .. file] = true
                else
                    log("Missing option declarations: " .. file)
                end
            end
        elseif line:match("^%s*[^%s#]") then
            log("Invalid launcher target: " .. line)
        end
    end
    local links = IRLauncher.readProjectText(dir .. "/launcher.assets") or ""
    local prefix = creation.root == "." and "" or creation.root .. "/"
    for line in links:gmatch("[^\r\n]+") do
        local path = line:match("^%s*(.-)%s*$")
        if path ~= "" and path:sub(1, 1) ~= "#" then
            if not path:match("^assets/") or path:find("..", 1, true) or path:find("[:\\]") or not indexed[prefix .. path] then
                log("Unknown shared asset: " .. path)
            else
                add(prefix .. path, true)
            end
        end
    end
    return project
end

function M.forTarget(project, target)
    local location = project.locations[target]
    local files = {}
    for _, file in ipairs(project.files) do
        local sibling = false
        if location then
            for _, other in pairs(project.locations) do
                if other ~= location and under(file.path, other) and not under(file.path, location) then
                    sibling = true
                    break
                end
            end
        end
        if not sibling or file.linked then files[#files + 1] = file end
    end
    local function priority(file)
        if file.name:lower():match("readme%.md$") or file.name == "GDD.md" then return 0 end
        if file.name:match("main%.lua$") or file.name:match("settings%.lua$") or file.name:match("config%.lua$") then return 1 end
        if location and under(file.path, location) then return 2 end
        return file.linked and 4 or 3
    end
    table.sort(files, function(a,b)
        local x, y = priority(a), priority(b)
        if x ~= y then return x < y end
        return a.name < b.name
    end)
    return files
end

function M.sources(project, target, dir)
    if project.sources[target] then return project.sources[target] end
    local location = project.locations[target] or dir
    local result = {}
    local declarations = project.declarations[target] or {}
    for _, file in ipairs(project.files) do
        if declarations[file.path] or (file.path:match("(.+)/") == location and
            (file.path:match("%.cpp$") or file.path:match("args%.hpp$"))) then
            local text = IRLauncher.readProjectText(file.path)
            if text and text:find('"--', 1, true) then result[#result+1] = text end
        end
    end
    project.sources[target] = table.concat(result, "\n")
    return project.sources[target]
end

local function addSceneNames(values, path)
    local lua = IRLauncher.readProjectText(path) or ""
    for name, names in lua:gmatch('IREnum%.register%s*%(%s*"([%w_]+)"%s*,%s*(%b{})') do
        if name:lower():match("scene.*state") then
            for value in names:gmatch('"([%w_]+)"') do values[#values+1] = value end
        end
    end
end

-- Suggestions are data, never evaluated project scripts. Only suggest paths
-- relative to this executable's bundle, never a sibling's checkout path.
function M.suggestions(project, target, dir)
    local location = project.locations[target] or dir
    local configs, scenes, prefabs = {}, {}, {}
    for _, file in ipairs(M.forTarget(project, target)) do
        if not file.linked and under(file.path, location) then
            local path = file.path:sub(#location + 2)
            if path == "main.lua" then
                addSceneNames(scenes, file.path)
            elseif path:match("^configs/.*%.prefab%.lua$") then
                prefabs[#prefabs+1] = path
            elseif path:match("^configs/.*%.lua$") or path:match("^scripts/.*presets/.*%.lua$") then
                local text = IRLauncher.readProjectText(file.path) or ""
                if ("\n" .. text):find("\n%s*config%s*=%s*{") then
                    configs[#configs+1] = path
                end
            end
        end
    end
    return {["--config-preset"]=configs, ["--scene"]=scenes, ["--load-prefab"]=prefabs}
end

return M
