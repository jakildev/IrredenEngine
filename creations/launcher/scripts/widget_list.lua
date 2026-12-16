local M = {}

-- Destruction drains on UPDATE. A Windows resize can render many layouts
-- before that happens, so retire the visuals and hitbox immediately.
function M.destroy(id)
    IRGui.setVisible(id, false)
    IRGui.destroyWidget(id)
end

function M.clear(widgets)
    for _, id in ipairs(widgets) do
        M.destroy(id)
    end
    for index = #widgets, 1, -1 do
        widgets[index] = nil
    end
end

return M
