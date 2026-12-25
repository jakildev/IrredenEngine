-- Runs the two host routes the demo does not take: the registry that
-- CODEGEN_SOURCES generates, and the lit suite on a live canvas. The run ends
-- after a fixed frame count, and a check still open by then fails it.

local kRenderedFrames = 30

IRRun.expect("codegen-component")
IRRun.expect("lit-frames")
IRRun.expect("canvas-text")

local Counter = IRComponent.HostFixtureCounter
assert(Counter, "the generated registry did not bind HostFixtureCounter")

local entity = IREntity.createVoxelEntity(
    C_LocalTransform.new(vec3.new(0.0, 0.0, 0.0)),
    C_VoxelSetNew.new(ivec3.new(8, 8, 8), Color.new(200, 120, 80, 255))
)
IREntity.addLuaComponent(entity, Counter)

local checked = false
local readCounter = IRSystem.registerSystem({
    name = "HostFixtureReadCounter",
    mode = "eval",
    components = { Counter },
    tick = function(arch)
        if checked then
            return
        end
        checked = true
        local count = arch.HostFixtureCounter:at(0).count
        if arch.length == 1 and count == 7 then
            IRRun.pass("codegen-component")
        else
            IRRun.fail("codegen-component: length " .. arch.length .. ", count " .. count)
        end
    end,
})

local update = IRPipeline.voxelUpdate()
table.insert(update, readCounter)
IRSystem.registerPipeline(IRTime.UPDATE, update)

local render = IRPipeline.worldRender()
assert(#render == 7, "worldRender created " .. #render .. " stages, expected 7")
table.insert(render, 1, IRPipeline.system(IRSystem.SystemName.TEXT_TO_TRIXEL))

local frames = 0
table.insert(render, IRSystem.registerSystem({
    name = "HostFixtureFrames",
    mode = "eval",
    components = { Counter },
    tick = function()
        IRCanvas.text("gui", "host canvas text", 12, 12)
        frames = frames + 1
        if frames == 1 then
            IRRun.pass("canvas-text")
        end
        if frames == kRenderedFrames then
            IRRun.pass("lit-frames")
            IRRun.finish()
        end
    end,
}))
table.insert(render, IRPipeline.system(IRSystem.SystemName.CANVAS_DRAW))
for _, id in ipairs(IRPipeline.present()) do
    table.insert(render, id)
end
IRSystem.registerPipeline(IRTime.RENDER, render)
