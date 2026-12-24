-- scale_stress: the collider scaling scene, run with --scale-stress in place
-- of main.lua. IRScaleStress.spawn() (C++) lays unit colliders on a lattice
-- from the --scale-* arguments; the two scene systems bracket the UPDATE
-- pipeline and print one SCALE_STRESS line at UPDATE tick 100.
IRScaleStress.spawn()

local SystemName = IRSystem.SystemName

-- The chunk systems follow the last classed system, so a collider keeps one
-- cadence class for a whole update.
local function finish(update)
    if IRScaleStress.classedMode() then
        table.insert(update, IRSystem.systemId(SystemName.PROPAGATE_CHUNK_MEMBERSHIP))
        table.insert(update, IRScaleStress.assignStartSystem())
        table.insert(update, IRSystem.systemId(SystemName.ASSIGN_CADENCE_CLASS))
        table.insert(update, IRScaleStress.assignEndSystem())
    end
    table.insert(update, IRScaleStress.summarySystem())
    IRSystem.registerPipeline(IRTime.UPDATE, update)
end

if IRScaleStress.responseMode() then
    -- No C_Velocity3D writer may sit between VELOCITY_3D and
    -- COLLISION_RESPONSE: the response recovers each body's sweep start from
    -- this tick's velocity.
    local update = { IRScaleStress.startSystem() }
    if IRScaleStress.sleepMode() then
        table.insert(update, IRSystem.systemId(SystemName.ACCELERATION_3D))
    end
    table.insert(update, IRSystem.systemId(SystemName.VELOCITY_3D))
    table.insert(update, IRSystem.systemId(SystemName.PROPAGATE_TRANSFORM))
    table.insert(update, IRSystem.systemId(SystemName.BUILD_COLLIDER_INDEX))
    table.insert(update, IRSystem.systemId(SystemName.COLLISION_RESPONSE))
    finish(update)
else
    finish({
        IRScaleStress.startSystem(),
        IRSystem.systemId(SystemName.VELOCITY_3D),
        IRSystem.systemId(SystemName.PROPAGATE_TRANSFORM),
        IRSystem.systemId(SystemName.BUILD_COLLIDER_INDEX),
        IRSystem.systemId(SystemName.COLLISION_EVENT_CLEAR),
        IRSystem.systemId(SystemName.COLLISION_NOTE_PLATFORM),
        IRSystem.systemId(SystemName.DISPATCH_LUA_OVERLAP),
    })
end

IRSystem.registerPipeline(IRTime.RENDER, {
    IRSystem.systemId(SystemName.TRIXEL_TO_FRAMEBUFFER),
    IRSystem.systemId(SystemName.FRAMEBUFFER_TO_SCREEN),
    IRSystem.systemId(SystemName.GUI_CANVAS_TO_SCREEN),
})
