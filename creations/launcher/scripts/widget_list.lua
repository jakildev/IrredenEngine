local L = require("launcher_layout")

local M = {}

function M.clear(widgets)
    for _, id in ipairs(widgets) do
        IRGui.destroyWidget(id)
        if IRTest then
            assert(not IRGui.isVisible(id), "retired widget still visible before UPDATE")
        end
    end
    for index = #widgets, 1, -1 do
        widgets[index] = nil
    end
end

-- Titles @p panel, @p width wide, with as much of @p text as its bar holds.
function M.title(panel, text, width)
    IRLauncher.setPanelTitle(panel, L.fit(text, width - 8))
end

-- Names live widget @p id as a click target of the scripted sessions.
function M.mark(name, id)
    if IRTest then
        IRTest.mark(name, id)
    end
    return id
end

return M
