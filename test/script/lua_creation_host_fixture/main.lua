-- A check still open at the frame cap fails the hosted run.

local kRenderedFrames = 30

IRRun.expect("codegen-component")
IRRun.expect("lit-frames")
IRRun.expect("canvas-text")
IRRun.expect("synthetic-key-action")

assert(IRCommand and IRCommand.registerAction, "the host must bind IRCommand.registerAction")
assert(type(IRInput.Key.V) == "number")
assert(type(IRInput.Modifier.SHIFT) == "number")
assert(type(IRInput.ButtonStatus.PRESSED) == "number")
assert(type(IRInput.InputType.KEY_MOUSE) == "number")

local actionId = "host-fixture.action"
local actionCalls = 0
assert(IRCommand.registerAction({
    id = actionId,
    keys = { "V" },
    run = function()
        actionCalls = actionCalls + 1
    end,
}))
assert(IRCommand.invokeAction(actionId))
assert(actionCalls == 1, "invokeAction must fire exactly once")
IRInput.beginSyntheticInput()
local moved, moveError = pcall(IRInput.injectMouseMove, 10.5, 12)
local moveErrorText = tostring(moveError)
assert(not moved and moveErrorText:find("whole window points", 1, true), moveErrorText)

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
            IRInput.injectButton(IRInput.KeyMouseButtons.kKeyButtonV, IRInput.ButtonStatuses.PRESSED)
        end
        if frames == kRenderedFrames then
            if actionCalls == 2 then
                IRRun.pass("synthetic-key-action")
            else
                IRRun.fail("expected two action calls (direct and synthetic key), got " .. actionCalls)
            end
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
