-- scale_stress: the collider scaling scene, run with --scale-stress in place
-- of main.lua. IRScaleStress.spawn() (C++) lays unit colliders on a lattice
-- from the --scale-* arguments; the two scene systems bracket the UPDATE
-- pipeline and print one SCALE_STRESS line at UPDATE tick 100.
IRScaleStress.spawn()

local SystemName = IRSystem.SystemName

if IRScaleStress.responseMode() then
    -- No C_Velocity3D writer may sit between VELOCITY_3D and
    -- COLLISION_RESPONSE: the response recovers each body's sweep start from
    -- this tick's velocity.
    IRSystem.registerPipeline(IRTime.UPDATE, {
        IRScaleStress.startSystem(),
        IRSystem.systemId(SystemName.VELOCITY_3D),
        IRSystem.systemId(SystemName.PROPAGATE_TRANSFORM),
        IRSystem.systemId(SystemName.BUILD_COLLIDER_INDEX),
        IRSystem.systemId(SystemName.COLLISION_RESPONSE),
        IRScaleStress.summarySystem(),
    })
else
    IRSystem.registerPipeline(IRTime.UPDATE, {
        IRScaleStress.startSystem(),
        IRSystem.systemId(SystemName.VELOCITY_3D),
        IRSystem.systemId(SystemName.PROPAGATE_TRANSFORM),
        IRSystem.systemId(SystemName.BUILD_COLLIDER_INDEX),
        IRSystem.systemId(SystemName.COLLISION_EVENT_CLEAR),
        IRSystem.systemId(SystemName.COLLISION_NOTE_PLATFORM),
        IRSystem.systemId(SystemName.DISPATCH_LUA_OVERLAP),
        IRScaleStress.summarySystem(),
    })
end

IRSystem.registerPipeline(IRTime.RENDER, {
    IRSystem.systemId(SystemName.TRIXEL_TO_FRAMEBUFFER),
    IRSystem.systemId(SystemName.FRAMEBUFFER_TO_SCREEN),
    IRSystem.systemId(SystemName.GUI_CANVAS_TO_SCREEN),
})
