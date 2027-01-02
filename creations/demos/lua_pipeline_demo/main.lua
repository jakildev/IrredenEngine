-- Sample creation with no C++: the generic Lua host runs this file.
-- Composes the UPDATE and RENDER pipelines from prefab systems and two
-- Lua-defined systems. The full modifier-resolver chain is in the UPDATE list so
-- any consumer system can read C_ResolvedFields downstream of it. The unit test
-- at test/script/lua_pipeline_register_test.cpp covers IRModifier.add's resolved-
-- value composition against a Lua-defined component; here we just prove
-- the wiring runs end-to-end through the game loop.
--
-- Also exercises the shared render-glue bindings: the
-- IRRender.setSun*/setSky* lighting setters and a RENDER-phase Lua system
-- that draws a HUD via IRGui.drawDisc / IRGui.drawLine / IRGui.fillRect onto
-- the gui canvas.

local SystemName = IRSystem.SystemName

IRCapture.setShots({
    { zoom = 4.0, x = 0, y = 0, label = "lua_pipeline_demo_zoom4" },
})

local lifetime = IRPipeline.system(SystemName.LIFETIME)
local update = IRPipeline.voxelUpdate({
    omit = {
        SystemName.LOD_UPDATE,
        SystemName.REBUILD_GRID_VOXELS,
        SystemName.REBUILD_GRID_VOXELS_IMPLICIT,
    },
})
local render = { IRPipeline.system(SystemName.TEXT_TO_TRIXEL) }
for _, id in ipairs(IRPipeline.unlitWorld()) do
    table.insert(render, id)
end
local present = IRPipeline.present({ with = { SystemName.DEBUG_OVERLAY, SystemName.SCREEN_TEXT } })

table.insert(update, lifetime)
for _, name in ipairs({
    SystemName.MODIFIER_DECAY,
    SystemName.GLOBAL_MODIFIER_DECAY,
    SystemName.LAMBDA_MODIFIER_DECAY,
    SystemName.MODIFIER_RESOLVE_GLOBAL,
    SystemName.MODIFIER_RESOLVE_EXEMPT,
    SystemName.MODIFIER_RESOLVE_LAMBDA,
}) do
    table.insert(update, IRPipeline.system(name))
end

table.insert(update, IRSystem.registerSystem({
    name = "TickCounterLua",
    -- The procedural voxel entity exercises this Lua-defined system alongside
    -- prefab SystemIds in the same pipeline.
    components = { IRComponent.C_LocalTransform },
    tick = function(arch)
        -- Reading the matching archetype proves the Lua tick executes.
        local _ = arch.length
    end,
}))

IRSystem.registerPipeline(IRTime.UPDATE, update)

-- Render-glue setters. The render manager exists by the time
-- main.lua runs, so these drive lighting from Lua without a per-creation
-- pass-through. There is no lit geometry in this demo, so the effect isn't
-- visible — the call simply exercises the shared binding at runtime.
IRRender.setSunDirection(0.4, 0.4, -1.0)
IRRender.setSunIntensity(1.0)
IRRender.setSkyColor(0.25, 0.3, 0.45)

-- Main-camera zoom surface. Under the continuous policy a write reads back
-- exactly; leaving it snaps the stored value to the nearest power of two. A
-- bad argument raises before anything is written. The policy is switched back
-- off and the zoom restored before the first frame, so the run renders at the
-- default snapped policy.
local initialZoom = IRRender.getCameraZoom()
IRRender.setCameraZoomContinuous(true)
local continuousOn = IRRender.isCameraZoomContinuous()
IRRender.setCameraZoom(2.5)
local continuousRead = IRRender.getCameraZoom()
local zoomRejected = not pcall(IRRender.setCameraZoom, "wide")
local policyRejected = not pcall(IRRender.setCameraZoomContinuous, 1)
local stateUnchanged = IRRender.getCameraZoom() == 2.5 and IRRender.isCameraZoomContinuous()
IRRender.setCameraZoomContinuous(false)
local continuousOff = IRRender.isCameraZoomContinuous()
local snappedRead = IRRender.getCameraZoom()
print(string.format(
    "[camera-zoom] continuous=%s, set=2.5, get=%g, continuous=%s, get=%g",
    tostring(continuousOn), continuousRead, tostring(continuousOff), snappedRead
))
print(string.format(
    "[camera-zoom] invalid_rejected=%s, state_unchanged=%s",
    tostring(zoomRejected and policyRejected), tostring(stateUnchanged)
))
assert(continuousOn and continuousRead == 2.5, "continuous zoom did not read back what was set")
assert(not continuousOff and snappedRead == 2, "leaving the continuous policy did not snap the zoom")
assert(zoomRejected and policyRejected and stateUnchanged, "a bad argument changed camera state")
IRRender.setCameraZoom(initialZoom)
print(string.format(
    "[camera-zoom] exit_continuous=%s, exit_zoom=%g",
    tostring(IRRender.isCameraZoomContinuous()), IRRender.getCameraZoom()
))

local recipe = dofile("scripts/procedural_voxel_recipe.lua")
local voxelSet = C_VoxelSetNew.new(
    ivec3.new(25, 25, 18),
    Color.new(0, 0, 0, 0),
    IRComponent.EntityAnchor.CENTER
)
local edits = recipe.build({ radius = 8, height = 14 })
voxelSet:batch(function(set)
    for _, voxel in ipairs(edits) do
        set:setVoxel(voxel.x, voxel.y, voxel.z, Color.new(voxel.r, voxel.g, voxel.b, 255))
    end
end)
IREntity.createVoxelEntity(C_LocalTransform.new(vec3.new(0.0, 0.0, 0.0)), voxelSet)

-- GUI shape draw. The shape-draw primitives are immediate-mode
-- onto the engine-default "gui" trixel canvas, so they must run every frame
-- from a RENDER-phase system. One marker entity (singleton) puts the HUD
-- system's archetype in scope so its tick fires once per frame.
local C_HudMarker = IRComponent.register("HudMarker", { dummy = 0 })
IREntity.singleton(C_HudMarker)

-- Composite entity: a root with two parts. The deferred creates are placed
-- at the first structural flush, before the staged call runs, so the
-- hierarchy verbs inside it see live entities.
local compositeRoot = IREntity.deferredCreate()
local compositeParts = { IREntity.deferredCreate(), IREntity.deferredCreate() }
IREntity.deferredCall(function()
    for _, part in ipairs(compositeParts) do
        IREntity.setParent(part, compositeRoot)
    end
    local children = 0
    IREntity.forEachChild(compositeRoot, function() children = children + 1 end)
    print(string.format("[hierarchy] children=%d", children))
end)

local hudDrawSysId = IRSystem.registerSystem({
    name = "HudDraw",
    components = { C_HudMarker },
    tick = function(arch)
        IRGui.drawDisc(40, 30, 18, { 235, 90, 70 })       -- filled disc
        IRGui.drawLine(8, 56, 96, 56, { 90, 200, 255 })   -- horizontal line
        IRGui.drawLine(40, 8, 40, 56, { 120, 235, 140 })  -- vertical line
        IRGui.fillRect(72, 12, 20, 12, { 240, 200, 60 })  -- filled rect

    end,
})

table.insert(render, hudDrawSysId)
IRGui.makeLabel(8, 72, "Lua builds this render pipeline.", { 235, 235, 235 }, {
    font = IRText.builtin(),
    size = 12,
})
table.insert(render, IRPipeline.system(SystemName.WIDGET_RENDER_LABEL))
for _, id in ipairs(present) do
    table.insert(render, id)
end
IRSystem.registerPipeline(IRTime.RENDER, render)
