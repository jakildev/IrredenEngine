-- Neutral fixture for IRVoxelEditor --module: five components, eight recipes
-- and one panel, so every registration path the editor hosts is exercised and
-- both the COMPONENTS and RECIPES lists hold more rows than they show.

IRComponent.register("TestModuleTag", {
    weight = 1,
    offset = { type = "vec3" },
})

-- More fields than one page of the COMPONENTS field area, which lists them by
-- name.
IRComponent.register("TestModuleWide", {
    a = 1,
    b = 1,
    c = 1,
    d = 1,
    e = 1,
    f = 1,
    g = 1,
})

-- Field names a table constructor cannot spell bare: a reserved word and a
-- punctuated name.
IRComponent.register("TestModuleKeys", {
    ["end"] = 1,
    ["max-value"] = 1,
})

-- The last two module rows: the second lies below the COMPONENTS view, and
-- the editor's own C++ rows follow it.
IRComponent.register("TestModuleSpare", {
    level = 1,
})

IRComponent.register("TestModuleBelow", {
    depth = 1,
})

-- A 1x1 column standing on the seeded ground plane (local z == size.z - 1)
-- at the set's centre; it grows toward -z, the editor's "up". Its `tip`
-- handle sits on the top cell and sets the height from the dragged cell's z.
IREditor.registerRecipe(
    "test_column",
    {
        { name = "height", type = IREditor.ParamType.INT, default = 5, min = 1, max = 8 },
    },
    function(values, size, mask)
        local cx = math.floor(size.x / 2)
        local cy = math.floor(size.y / 2)
        local cells = {}
        for i = 1, values.height do
            local z = size.z - 1 - i
            local class = mask.at(cx, cy, z)
            if class ~= "hole" then
                local color = class == "glow" and { r = 80, g = 220, b = 240 }
                    or { r = 220, g = 140, b = 60 }
                cells[#cells + 1] = { cx, cy, z, color }
            end
        end
        return cells
    end,
    {
        classes = { "glow", "hole" },
        handles = {
            {
                name = "tip",
                params = { "height" },
                at = function(values, size)
                    return {
                        math.floor(size.x / 2),
                        math.floor(size.y / 2),
                        size.z - 1 - values.height,
                    }
                end,
                drag = function(values, size, point)
                    return { height = size.z - 1 - point.z }
                end,
            },
        },
    }
)

-- A one-cell-thick square frame on the set's centre layer, around its centre
-- column: the cells whose larger X / Y distance from that column is `half`.
IREditor.registerRecipe(
    "test_frame",
    {
        { name = "half", type = IREditor.ParamType.INT, default = 1, min = 1, max = 4 },
    },
    function(values, size)
        local cx = math.floor(size.x / 2)
        local cy = math.floor(size.y / 2)
        local cz = math.floor(size.z / 2)
        local half = values.half
        local cells = {}
        for dy = -half, half do
            for dx = -half, half do
                if math.max(math.abs(dx), math.abs(dy)) == half then
                    cells[#cells + 1] = { cx + dx, cy + dy, cz, { r = 90, g = 170, b = 230 } }
                end
            end
        end
        return cells
    end
)

-- One cell at the set's centre, on the centre layer.
IREditor.registerRecipe("test_dot", {}, function(values, size)
    return { { math.floor(size.x / 2), math.floor(size.y / 2), math.floor(size.z / 2) } }
end)

-- A 1x1 column like test_column's, two cells off the centre in +X and +Y.
IREditor.registerRecipe("test_post", {}, function(values, size)
    local x = math.floor(size.x / 2) + 2
    local y = math.floor(size.y / 2) + 2
    return { { x, y, size.z - 2 }, { x, y, size.z - 3 } }
end)

-- A bar from the set's centre column toward +X, three cells above the centre
-- layer, `length` cells past that column. Its `end` handle sits on the last
-- cell, off every axis through the part's pivot, so a turn of the part moves
-- it; the length is read from the dragged cell's X.
IREditor.registerRecipe(
    "test_arm",
    {
        { name = "length", type = IREditor.ParamType.INT, default = 1, min = 1, max = 4 },
    },
    function(values, size)
        local cx = math.floor(size.x / 2)
        local cy = math.floor(size.y / 2)
        local z = math.floor(size.z / 2) - 3
        local cells = {}
        for i = 0, values.length do
            cells[#cells + 1] = { cx + i, cy, z, { r = 200, g = 120, b = 220 } }
        end
        return cells
    end,
    {
        handles = {
            {
                name = "end",
                params = { "length" },
                at = function(values, size)
                    return {
                        math.floor(size.x / 2) + values.length,
                        math.floor(size.y / 2),
                        math.floor(size.z / 2) - 3,
                    }
                end,
                drag = function(values, size, point)
                    return { length = point.x - math.floor(size.x / 2) }
                end,
            },
        },
    }
)

IREditor.registerRecipe(
    "test_pages",
    {
        { name = "a", type = IREditor.ParamType.INT, default = 1, min = 0, max = 4 },
        { name = "b", type = IREditor.ParamType.INT, default = 1, min = 0, max = 4 },
        { name = "c", type = IREditor.ParamType.INT, default = 1, min = 0, max = 4 },
        { name = "x", type = IREditor.ParamType.INT, default = 1, min = 0, max = 4 },
        { name = "y", type = IREditor.ParamType.INT, default = 1, min = 0, max = 4 },
    },
    function(values, size)
        local cx = math.floor(size.x / 2)
        local cy = math.floor(size.y / 2)
        return { { cx + values.x, cy + values.y, size.z - 2, { r = 210, g = 80, b = 180 } } }
    end
)

-- One cell per lattice point of a stepped FLOAT: `ratio` on its 0.25 lattice
-- is k / 4 exactly, and fills column k of a row along +X above the ground;
-- any other value fills the `raw` marker cell instead. The lattice points sit
-- between slider trixels (11 steps on the 112-trixel track), so a drag the
-- slider did not snap holds a raw value. The `knob` handle sits on the filled
-- cell and returns a value 0.1 past the dragged cell's lattice point.
local function ratioRow(size)
    return math.floor(size.x / 2) - 5, math.floor(size.y / 2), size.z - 2
end

IREditor.registerRecipe(
    "test_ratio",
    {
        {
            name = "ratio",
            type = IREditor.ParamType.FLOAT,
            default = 0.75,
            min = 0,
            max = 2.75,
            step = 0.25,
        },
        {
            name = "canonical",
            type = IREditor.ParamType.FLOAT,
            default = 0.7,
            min = 0.4,
            max = 0.9,
            step = 0.025,
        },
    },
    function(values, size)
        local x0, y, z = ratioRow(size)
        local k = values.ratio * 4
        if k == math.floor(k) then
            return { { x0 + k, y, z, { r = 240, g = 200, b = 70 } } }
        end
        return { { x0 + 5, y + 3, z, { r = 240, g = 60, b = 60 } } }
    end,
    {
        handles = {
            {
                name = "knob",
                params = { "ratio" },
                at = function(values, size)
                    local x0, y, z = ratioRow(size)
                    return { x0 + values.ratio * 4, y, z }
                end,
                drag = function(values, size, point)
                    local x0 = ratioRow(size)
                    return { ratio = (point.x - x0) / 4 + 0.1 }
                end,
            },
        },
    }
)

-- A 1x1 column two cells off the centre in -X and +Y, `depth` cells tall; the
-- last recipe, so it lies below the RECIPES view.
IREditor.registerRecipe(
    "test_below",
    {
        { name = "depth", type = IREditor.ParamType.INT, default = 1, min = 1, max = 4 },
    },
    function(values, size)
        local x = math.floor(size.x / 2) - 2
        local y = math.floor(size.y / 2) + 2
        local cells = {}
        for i = 1, values.depth do
            cells[#cells + 1] = { x, y, size.z - 1 - i, { r = 120, g = 200, b = 90 } }
        end
        return cells
    end
)

IREditor.registerPanel("TestModulePanel", function(x, y, w, h)
    IRGui.makeLabel(x + 4, y + 18, "MODULE LOADED")
    IRGui.makeLabel(x + 4, y + 32, "FIELD ROW")
end)

local session_expect = require("session_expect")

local function check_session(condition, session, message)
    if not condition then
        session:recordError(message)
    end
end

IREditor.registerSession("test_module_files", function(session)
    if IRFile == nil then
        session:recordError("IRFile is nil; pass --module-files <dir>")
    else
        local path = "nested/module-settings.lua"
        local text = "first line\nsecond line\r\nprofile = alpha beta"
        check_session(IRFile.writeText(path, text), session, "IRFile.writeText failed")
        check_session(IRFile.readText(path) == text, session, "IRFile.readText changed bytes")
        check_session(IRFile.mtime(path) ~= 0, session, "IRFile.mtime returned zero")
        check_session(
            IRFile.writeText("../escape.txt", "escape") == false,
            session,
            "IRFile.writeText accepted .."
        )
        check_session(
            IRFile.readText("../escape.txt") == nil,
            session,
            "IRFile.readText accepted .."
        )
        check_session(
            IRFile.writeText(IREditor.moduleArg(), "outside") == false,
            session,
            "IRFile.writeText accepted an absolute path"
        )
        check_session(
            IRFile.readText(IREditor.moduleArg()) == nil,
            session,
            "IRFile.readText accepted an absolute path"
        )
    end
    session:expectPartCount(0, "module_files_checked")
end)

IREditor.registerSession("test_module_arg", function(session)
    check_session(
        IREditor.moduleArg() == session_expect.moduleArg,
        session,
        "IREditor.moduleArg changed the launch string"
    )
    session:expectPartCount(0, "module_arg_checked")
end)

IREditor.registerSession("test_module_arg_absent", function(session)
    check_session(IREditor.moduleArg() == "", session, "IREditor.moduleArg default is not empty")
    session:expectPartCount(0, "module_arg_absent_checked")
end)

IREditor.registerSession("test_parts", function(session)
    local size = session:sceneSize()
    local center = {
        x = math.floor(size.x / 2),
        y = math.floor(size.y / 2),
        z = math.floor(size.z / 2),
    }
    local blob_front = { center.x, center.y, center.z - 2 }
    local painted = { center.x, center.y, center.z - 3 }

    session:segment("bake")
    session:addVoxelPart()
    session:bakeSphere(1.9)
    session:expectPartOccupancy(0, blob_front, true, "blob_baked")

    session:segment("before_click")
    session:expectPartOccupancy(0, painted, false, "before_click_empty")
    session:segment("click")
    session:click(painted)
    session:expectPartOccupancy(0, painted, true, "clicked_cell_filled")

    session:segment("array_and_band")
    session:applyRadialArray(2)
    session:dragLodSlider(IREditor.SliderTarget.LOD_FINE, 3)
    session:dragLodSlider(IREditor.SliderTarget.LOD_TIER, 0)
    session:expectPartCount(3, "three_parts_before_save")
    session:expectPartGated(2, true, 0, "selected_copy_band_set")

    session:segment("save")
    session:save()
    session:segment("clear")
    session:clearEntityScene()
    session:segment("reload")
    session:reload()
    session:expectPartOccupancy(0, painted, true, "reload_occupancy")
    session:expectPartCount(3, "reload_part_count")
    session:expectPartGated(2, true, 0, "reload_band")
end)

IREditor.registerSession("test_recipe_attach", function(session)
    local size = session:sceneSize()
    local x = math.floor(size.x / 2)
    local y = math.floor(size.y / 2)
    local recipe_cell = { x, y, size.z - 4 }
    local click_target = { x, y, size.z - 5 }

    session:segment("apply")
    session:addVoxelPart()
    session:expectComponentValue(
        0, "TestModuleTag", "weight", nil, true, "component_absent_before_attach")
    session:applyRecipe("test_column", { height = 3 })
    session:expectPartOccupancy(0, recipe_cell, true, "recipe_cell_filled")
    session:expectPartOccupancy(0, click_target, false, "click_target_empty_before_click")

    session:segment("click")
    session:click(click_target)
    session:expectPartOccupancy(0, click_target, true, "click_target_filled")

    session:segment("component")
    session:attachComponent("TestModuleTag")
    session:setComponentField("TestModuleTag", "weight", "7")
    session:expectComponentValue(0, "TestModuleTag", "weight", 7, true, "field_set_to_seven")

    session:segment("save")
    session:save()
    session:segment("clear")
    session:clearEntityScene()
    session:segment("reload")
    session:reload()
    session:expectPartOccupancy(0, click_target, true, "clicked_cell_survives_reload")
    session:expectComponentValue(0, "TestModuleTag", "weight", 7, true, "field_survives_reload")
    session:expectComponentValue(
        0, "TestModuleTag", "weight", 1, false, "field_is_not_default_after_reload")
end)

IREditor.registerSession("test_recipe_pages", function(session)
    local size = session:sceneSize()
    local x = math.floor(size.x / 2)
    local y = math.floor(size.y / 2)

    session:segment("paged_recipe")
    session:addVoxelPart()
    session:applyRecipe("test_pages", { x = 3, y = 2 })
    session:expectRecipePager(true, "pager_present_for_five_params")
    session:expectPartOccupancy(0, { x + 3, y + 2, size.z - 2 }, true, "paged_values_filled")
    session:expectPartOccupancy(0, { x + 1, y + 1, size.z - 2 }, false, "defaults_differ")

    session:segment("single_page_recipe")
    session:applyRecipe("test_column", { height = 3 })
    session:expectRecipePager(false, "pager_absent_for_one_param")
end)

IREditor.registerSession("test_class_paint", function(session)
    local size = session:sceneSize()
    local x = math.floor(size.x / 2)
    local y = math.floor(size.y / 2)
    local first = { x, y, size.z - 2 }
    local second = { x, y, size.z - 3 }
    local height_five = { x, y, size.z - 6 }
    local height_seven = { x, y, size.z - 8 }

    session:segment("paint")
    session:addVoxelPart()
    session:applyRecipe("test_column", { height = 3 })
    session:paintClass(first, "hole")
    session:paintClass(second, "hole")
    session:expectPartCellClass(0, first, "hole", "first_hole_recorded")
    session:expectPartCellClass(0, second, "hole", "second_hole_recorded")
    session:expectPartOccupancy(0, first, false, "first_hole_empty")
    session:expectPartOccupancy(0, second, false, "second_hole_empty")

    session:segment("reapply")
    session:applyRecipe("test_column", { height = 5 })
    session:expectPartOccupancy(0, first, false, "first_hole_survives_reapply")
    session:expectPartOccupancy(0, second, false, "second_hole_survives_reapply")
    session:expectPartOccupancy(0, height_five, true, "part_zero_reapply_reaches_height_five")

    session:segment("array_copy")
    session:applyRadialArray(2)
    session:expectPartCellClass(2, first, "hole", "array_copy_inherits_first_hole")
    session:paintClass(height_five, "hole")
    session:expectPartCellClass(2, height_five, "hole", "array_copy_records_new_hole")
    session:expectPartOccupancy(2, height_five, false, "array_copy_new_hole_empty")

    session:segment("control")
    session:addVoxelPart()
    session:applyRecipe("test_column", { height = 5 })
    session:expectPartOccupancy(3, first, true, "unmasked_control_first_filled")
    session:expectPartOccupancy(3, second, true, "unmasked_control_second_filled")

    session:segment("undo")
    session:paintClass(first, "hole")
    session:expectPartOccupancy(3, first, false, "control_hole_empty")
    session:segment("undo_fire")
    session:chordKey(IRInput.Key.LEFT_CONTROL, IRInput.Key.Z)
    session:expectPartOccupancy(3, first, true, "undo_restores_cell")
    session:expectPartCellClass(3, first, nil, "undo_clears_class")

    session:segment("unclassed")
    session:addVoxelPart()
    session:applyRecipe("test_dot", {})
    local below_center = { x, y, math.floor(size.z / 2) - 1 }
    session:click(below_center)
    session:expectPartOccupancy(4, below_center, true, "unclassed_part_paints_normally")

    session:segment("save")
    session:save()
    session:segment("clear")
    session:clearEntityScene()
    session:segment("reload")
    session:reload()
    session:applyRecipe("test_column", { height = 7 })
    session:expectPartCellClass(0, first, "hole", "first_hole_roundtrips")
    session:expectPartCellClass(0, second, "hole", "second_hole_roundtrips")
    session:expectPartOccupancy(0, first, false, "first_hole_empty_after_reload")
    session:expectPartOccupancy(0, second, false, "second_hole_empty_after_reload")
    session:expectPartOccupancy(0, height_seven, true, "part_zero_reapply_reaches_height_seven")
end)

-- Drags test_column's tip handle on a part: it lengthens the column, shortens
-- it (clearing a cell the lengthening made and one APPLY made, which an
-- additive re-apply would keep), clamps a drag past max with a class hole
-- painted on the tip (the re-apply keeps it), and undoes and redoes that drag. The handle exists only in transform mode, and at height 8 it
-- sits under the part's gizmo, which still owns every pixel it had before the
-- handle existed.
IREditor.registerSession("test_recipe_handle", function(session)
    local size = session:sceneSize()
    local x = math.floor(size.x / 2)
    local y = math.floor(size.y / 2)
    local function top(height)
        return { x, y, size.z - 1 - height }
    end
    -- A target keeps the coordinate sum of the handle's point, so it lies on
    -- the screen plane the drag is read on: each cell it moves in z it moves
    -- back in x.
    local function onPlane(height, newHeight)
        local from = top(height)
        local dz = height - newHeight
        return { from[1] - dz, from[2], from[3] + dz }
    end

    session:segment("gizmo_baseline")
    session:addVoxelPart()
    session:toggleTransformMode()
    session:expectGizmoHandleTexels("part_gizmo_before_any_handle")

    session:segment("apply")
    session:toggleTransformMode()
    session:applyRecipe("test_column", { height = 3 })
    session:expectRecipeValue(0, "height", 3, "applied_height")
    session:expectPartMatchesRecipe(0, "applied_cells_match")
    session:expectRecipeHandleTexels("tip", false, "no_handle_outside_transform_mode")

    session:segment("handle_drawn")
    session:toggleTransformMode()
    session:expectRecipeHandleTexels("tip", true, "handle_drawn_in_transform_mode")
    session:expectPartOccupancy(0, top(4), false, "cell_above_tip_empty_before_drag")

    session:segment("lengthen")
    session:dragRecipeHandle("tip", onPlane(3, 4))
    session:expectRecipeValue(0, "height", 4, "lengthened_height")
    session:expectPartMatchesRecipe(0, "lengthened_cells_match")
    session:expectPartOccupancy(0, top(4), true, "cell_above_old_tip_filled")

    session:segment("shorten")
    session:dragRecipeHandle("tip", onPlane(4, 1))
    session:expectRecipeValue(0, "height", 1, "shortened_height")
    session:expectPartMatchesRecipe(0, "shortened_cells_match")
    session:expectPartOccupancy(0, top(4), false, "cell_the_drag_filled_cleared")
    session:expectPartOccupancy(0, top(3), false, "cell_apply_filled_cleared")

    session:segment("hole")
    session:toggleTransformMode()
    session:paintClass(top(1), "hole")
    session:expectPartOccupancy(0, top(1), false, "tip_hole_carved")

    session:segment("past_max")
    session:toggleTransformMode()
    session:dragRecipeHandle("tip", onPlane(1, 10))
    session:expectRecipeValue(0, "height", 8, "height_clamped_to_max")
    session:expectPartMatchesRecipe(0, "clamped_cells_match")
    session:expectPartOccupancy(0, top(1), false, "drag_keeps_the_hole")
    session:expectRecipeHandleTexels("tip", true, "handle_drawn_under_the_gizmo")
    session:expectGizmoHandleTexelsUnchanged("handle_steals_no_gizmo_pixel")

    session:segment("undo")
    session:chordKey(IRInput.Key.LEFT_CONTROL, IRInput.Key.Z)
    session:expectRecipeValue(0, "height", 1, "undo_restores_height")
    session:expectPartMatchesRecipe(0, "undo_restores_cells")
    session:expectPartOccupancy(0, top(5), false, "undo_clears_dragged_cell")

    session:segment("redo")
    session:chordKey(IRInput.Key.LEFT_CONTROL, IRInput.Key.Y)
    session:expectRecipeValue(0, "height", 8, "redo_restores_height")
    session:expectPartMatchesRecipe(0, "redo_restores_cells")
    session:expectPartOccupancy(0, top(5), true, "redo_refills_dragged_cell")
end)

-- A recipe handle on a turned part: a radial array's COPY YAW turns the
-- selected copy a quarter turn about Z, so the bar its `end` handle sits on
-- runs along world +Y. A turned GRID part re-voxelizes its span and draws no
-- handle; in DETACHED REVOX the handle is drawn and read through the turn.
IREditor.registerSession("test_recipe_handle_turned", function(session)
    local size = session:sceneSize()
    local x = math.floor(size.x / 2)
    local y = math.floor(size.y / 2)
    local z = math.floor(size.z / 2) - 3
    local copy = 2

    session:segment("apply")
    session:addVoxelPart()
    session:applyRecipe("test_arm", { length = 2 })
    session:expectRecipeValue(0, "length", 2, "applied_length")

    session:segment("array")
    session:applyRadialArray(2, 4, 90)
    session:expectPartCount(3, "two_copies_plus_source")
    session:expectPartYaw(copy, 90, 0.01, "selected_copy_quarter_turned")
    session:expectRecipeValue(copy, "length", 2, "copy_inherits_the_binding")

    session:segment("grid_turned")
    session:toggleTransformMode()
    session:expectRecipeHandleTexels("end", false, "turned_grid_copy_draws_no_handle")

    session:segment("detach")
    session:selectPartMode(IRComponent.RotationMode.DETACHED_REVOXELIZE)
    session:expectRotationMode(
        copy, IRComponent.RotationMode.DETACHED_REVOXELIZE, "copy_detached_revox")

    session:segment("handle_drawn")
    session:expectRecipeHandleTexels("end", true, "turned_detached_handle_drawn")

    -- Two cells further out in local X and two up: on a quarter-turned part
    -- that is +2 in world Y and -2 in Z, the same world coordinate sum.
    session:segment("lengthen")
    session:dragRecipeHandle("end", { x + 4, y, z - 2 })
    session:expectRecipeValue(copy, "length", 4, "turned_copy_lengthened")
    session:expectPartMatchesRecipe(copy, "turned_copy_cells_match")
    session:expectPartOccupancy(copy, { x + 4, y, z }, true, "turned_copy_new_end_filled")
    session:expectRecipeValue(0, "length", 2, "source_keeps_its_length")
end)

-- test_ratio's stepped FLOAT through APPLY at an explicit lattice value, at
-- its omitted default, and through a handle drag whose result is off the
-- lattice. Every cell checked is test_ratio's column for a lattice point; the
-- raw marker is the cell an unsnapped value fills.
IREditor.registerSession("test_recipe_float_step", function(session)
    local size = session:sceneSize()
    local x0 = math.floor(size.x / 2) - 5
    local y = math.floor(size.y / 2)
    local z = size.z - 2
    local function column(k)
        return { x0 + k, y, z }
    end
    local raw = { x0 + 5, y + 3, z }

    session:segment("arm")
    session:addVoxelPart()
    session:expectPartOccupancy(0, column(6), false, "lattice_cell_empty_before_apply")

    session:segment("explicit")
    session:applyRecipe("test_ratio", { ratio = 1.5, canonical = 0.7 })
    session:expectRecipeValue(0, "ratio", 1.5, "explicit_ratio_bound")
    session:expectRecipeValue(0, "canonical", 0.7, "explicit_canonical_bound")
    session:expectPartOccupancy(0, column(6), true, "explicit_lattice_cell_filled")
    session:expectPartOccupancy(0, column(7), false, "explicit_next_lattice_cell_empty")
    session:expectPartOccupancy(0, column(5), false, "explicit_previous_lattice_cell_empty")
    session:expectPartOccupancy(0, raw, false, "explicit_raw_marker_empty")

    session:segment("default_arm")
    session:addVoxelPart()
    session:expectPartOccupancy(1, column(3), false, "default_cell_empty_before_apply")

    session:segment("default")
    session:applyRecipe("test_ratio", {})
    session:expectRecipeValue(1, "ratio", 0.75, "default_ratio_bound")
    session:expectRecipeValue(1, "canonical", 0.7, "default_canonical_bound")
    session:expectPartOccupancy(1, column(3), true, "default_lattice_cell_filled")
    session:expectPartOccupancy(1, column(4), false, "default_next_lattice_cell_empty")
    session:expectPartOccupancy(1, raw, false, "default_raw_marker_empty")

    session:segment("handle_arm")
    session:addVoxelPart()
    session:applyRecipe("test_ratio", { ratio = 2 })
    session:expectPartOccupancy(2, column(8), true, "handle_start_cell_filled")
    session:expectPartOccupancy(2, column(10), false, "handle_target_cell_empty_before_drag")

    -- Two cells out in X and two up keeps at's world coordinate sum. drag
    -- returns 2.6 there, which the stepped param snaps to 2.5.
    session:segment("handle_drag")
    session:toggleTransformMode()
    session:dragRecipeHandle("knob", { x0 + 10, y, z - 2 })
    session:expectRecipeValue(2, "ratio", 2.5, "dragged_ratio_snapped")
    session:expectPartMatchesRecipe(2, "dragged_cells_match")
    session:expectPartOccupancy(2, column(10), true, "dragged_lattice_cell_filled")
    session:expectPartOccupancy(2, column(8), false, "drag_start_cell_cleared")
    session:expectPartOccupancy(2, raw, false, "dragged_raw_marker_empty")
end)

-- Reaches rows below both list views by name alone: the last recipe, the last
-- module component, and the C++ C_AutoSpin row after it.
IREditor.registerSession("test_list_scroll", function(session)
    local size = session:sceneSize()
    local x = math.floor(size.x / 2) - 2
    local y = math.floor(size.y / 2) + 2
    local recipe_top = { x, y, size.z - 4 }
    local spin = 0.25

    session:segment("arm")
    session:addVoxelPart()
    session:expectPartOccupancy(0, recipe_top, false, "below_view_recipe_cell_empty_before_apply")
    session:expectComponentValue(
        0, "TestModuleBelow", "depth", nil, true, "below_view_component_absent_before_attach")
    session:expectPartSpinRate(0, spin, false, "spin_absent_before_attach")

    session:segment("recipe")
    session:applyRecipe("test_below", { depth = 3 })
    session:expectPartOccupancy(0, recipe_top, true, "below_view_recipe_cell_filled")

    session:segment("module_component")
    session:attachComponent("TestModuleBelow")
    session:setComponentField("TestModuleBelow", "depth", "6")
    session:expectComponentValue(0, "TestModuleBelow", "depth", 6, true, "below_view_field_set")

    session:segment("engine_component")
    session:attachComponent("C_AutoSpin")
    session:setComponentOverrides(
        "C_AutoSpin", "{ axis = { 0, 0, 1 }, radiansPerFrame = " .. spin .. " }")
    session:expectPartSpinRate(0, spin, true, "engine_row_spin_set")

    session:segment("save")
    session:save()
    session:segment("clear")
    session:clearEntityScene()
    session:segment("reload")
    session:reload()
    session:expectPartOccupancy(0, recipe_top, true, "below_view_recipe_cell_survives_reload")
    session:expectComponentValue(
        0, "TestModuleBelow", "depth", 6, true, "below_view_field_survives_reload")
    session:expectPartSpinRate(0, spin, true, "engine_row_spin_survives_reload")
end)

IREditor.registerSession("test_single", function(session)
    local size = session:sceneSize()
    local cell = { math.floor(size.x / 2), math.floor(size.y / 2), size.z - 2 }
    session:segment("place")
    session:click(cell)
    session:expectOccupancy(cell, true, "single_cell_placed")
    session:segment("save")
    session:save()
end)

IREditor.registerSession("test_radius", function(session)
    local size = session:sceneSize()
    local pivot = {
        x = session:sceneOrigin().x + (size.x - 1) / 2,
        y = session:sceneOrigin().y + (size.y - 1) / 2,
        z = session:sceneOrigin().z + (size.z - 1) / 2,
    }
    local blob_front = {
        math.floor(size.x / 2),
        math.floor(size.y / 2),
        math.floor(size.z / 2) - 2,
    }
    local painted = { blob_front[1] + 1, blob_front[2], blob_front[3] - 1 }

    session:segment("bake")
    session:addVoxelPart()
    session:bakeSphere(1.9)

    session:segment("radius_array")
    session:applyRadialArray(2, 8)
    session:expectPartTransform(
        2, { pivot.x - 8, pivot.y, pivot.z }, 0.001, true, "copy_one_at_radius_8"
    )
    session:expectPartOccupancy(2, blob_front, true, "copy_blob_at_radius_8")
    session:click(painted)
    session:expectPartOccupancy(2, painted, true, "copy_cell_at_radius_8")
end)

IREditor.registerSession("test_yaw", function(session)
    session:segment("bake")
    session:addVoxelPart()
    session:bakeSphere(1.9)

    session:segment("yaw_array")
    session:applyRadialArray(3, 4, 60)
    session:expectPartYaw(2, 60, 0.01, "copy_one_yaw_60")
    session:expectPartYaw(3, 120, 0.01, "copy_two_yaw_120")
end)

IREditor.registerSession("test_unreachable", function(session)
    session:click({ 0, 0, 0 })
end)

-- The arm's -Y face projects inside GRID at 22x zoom. This is an
-- expected-failing session: the scene-press assertion must name the swallowed click.
IREditor.registerSession("test_click_under_panel", function(session)
    session:addVoxelPart()
    session:applyRecipe("test_arm", { length = 4 })
    session:segment("click", 22)
    session:click({ 12, 7, 5 })
    session:expectPartOccupancy(0, { 12, 7, 5 }, true, "on_end_filled")
end)

IREditor.registerSession("test_click_after_focus", function(session)
    session:addVoxelPart()
    session:applyRecipe("test_arm", { length = 4 })
    session:segment("click", 22)
    session:clickGui({ 910, 69 })
    session:click({ 12, 7, 5 })
    session:expectPartOccupancy(0, { 12, 7, 5 }, true, "on_end_filled")
end)

-- At the default scene size the BAKE slider can hold a radius either side of
-- 2.0981 for this request, where the sphere gains 32 cells, (7, 7, 5) among
-- them. bakeSphere refuses it, so the part stays clear and the click has
-- nothing to pick.
IREditor.registerSession("test_bake_radius_guard", function(session)
    session:segment("bake")
    session:addVoxelPart()
    session:bakeSphere(2.095)
    session:segment("click")
    session:click({ 7, 7, 5 })
    session:segment("save")
    session:save()
end)

IREditor.registerSession("test_recipe_reapply", function(session)
    local size = session:sceneSize()
    local x, y = math.floor(size.x / 2), math.floor(size.y / 2)
    local function cell(height) return { x, y, size.z - 1 - height } end

    session:segment("generated")
    session:addVoxelPart()
    session:applyRecipe("test_column", { height = 5 })
    session:expectPartAuthoredCount(0, 5, "five_generated")
    session:expectPartMatchesRecipe(0, "initial_matches")

    session:segment("shrink")
    session:applyRecipe("test_column", { height = 2 })
    session:expectPartAuthoredCount(0, 2, "shrink_replaces")
    session:expectPartOccupancy(0, cell(5), false, "old_tip_removed")
    session:expectPartMatchesRecipe(0, "shrink_matches")

    session:segment("undo_shrink")
    session:chordKey(IRInput.Key.LEFT_CONTROL, IRInput.Key.Z)
    session:expectPartAuthoredCount(0, 5, "undo_restores_five")
    session:expectRecipeValue(0, "height", 5, "undo_restores_binding")

    session:segment("redo_shrink")
    session:chordKey(IRInput.Key.LEFT_CONTROL, IRInput.Key.Y)
    session:expectPartAuthoredCount(0, 2, "redo_restores_two")
    session:expectRecipeValue(0, "height", 2, "redo_restores_binding")

    session:segment("expand")
    session:applyRecipe("test_column", { height = 4 })
    session:expectPartAuthoredCount(0, 4, "expand_replaces")
    session:expectPartMatchesRecipe(0, "expand_matches")

    session:segment("manual_color")
    session:selectPaletteSwatch(3)
    -- The RECOLOR toolbar button's centre.
    session:clickGui({147.5, 69})
    -- PAINT hits the anchor face; the occupancy-only click model is unused below.
    session:clickFace(cell(4), {0, 0, -1})
    session:expectVoxelColor(cell(4), 3, "manual_color_applied")

    session:segment("reapply_keeps_color")
    session:applyRecipe("test_column", { height = 5 })
    session:expectPartAuthoredCount(0, 5, "expanded_with_manual_color")
    session:expectVoxelColor(cell(4), 3, "manual_color_preserved")
    session:expectPartOccupancy(0, cell(5), true, "new_tip_added")
    session:expectRecipeValue(0, "height", 5, "updated_binding")
end)

IREditor.registerSession("test_dock_rails", function(session)
    session:segment("all_panels", 4)
    session:clickGui({380, 42})
    session:expectCameraZoom(4, true, "workspace_preserves_zoom")

    session:segment("scroll_left_rail", 4)
    session:wheelGui({208, 500}, 24)
    session:expectCameraZoom(4, true, "left_rail_owns_scroll")

    session:segment("scroll_right_rail", 4)
    session:wheelGui({1598, 500}, 24)
    session:expectCameraZoom(4, true, "right_rail_owns_scroll")

    session:segment("return_rails", 4)
    session:wheelGui({208, 500}, -24)
    session:wheelGui({1598, 500}, -24)
    session:expectCameraZoom(4, true, "return_rails_preserves_zoom")

    session:segment("open_shapes", 4)
    session:clickGui({350, 68})
    session:expectCameraZoom(4, true, "shape_panel_preserves_zoom")

    session:segment("scroll_shapes_away", 4)
    session:wheelGui({1598, 500}, 24)
    session:expectCameraZoom(4, true, "shape_rail_owns_scroll")

    session:segment("close_scrolled_shapes", 4)
    session:tapKey(IRInput.Key.ESCAPE)
    session:wheelGui({1598, 500}, -24)
    session:expectCameraZoom(4, true, "closing_scrolled_panel_keeps_editor_open")
end)
