-- A creation with no C++: 4,096 agents cross an obstacle field between two
-- goals. steering_schema.lua holds the components and systems; this file builds
-- the scene, the pipelines, the shots and the run verdict.

local SystemName = IRSystem.SystemName

local kAgentCount = 4096
local kPlacementSeed = 7
local kWallHeight = 4

local kField = { cellSize = 2, minX = -72, minY = -48, maxX = 72, maxY = 48 }
-- Goal N is the target of flow field N - 1.
local kGoals = {
    { x = -56, y = 0, padColor = Color.new(120, 75, 30, 255) },
    { x = 56, y = 0, padColor = Color.new(40, 80, 115, 255) },
}
local kObstacles = {
    -- The dividing wall and its two gates.
    { minX = -2, minY = -48, maxX = 2, maxY = -26 },
    { minX = -2, minY = -10, maxX = 2, maxY = 10 },
    { minX = -2, minY = 26, maxX = 2, maxY = 48 },
    { minX = -34, minY = -12, maxX = -30, maxY = 12 },
    { minX = 30, minY = -12, maxX = 34, maxY = 12 },
    { minX = -20, minY = -22, maxX = -14, maxY = -16 },
    { minX = -20, minY = 16, maxX = -14, maxY = 22 },
    { minX = 14, minY = -22, maxX = 20, maxY = -16 },
    { minX = 14, minY = 16, maxX = 20, maxY = 22 },
}
-- Each half starts on the far side of the wall from its goal. The front rows
-- reach past it, so the first arrival comes within 100 updates.
local kGroups = {
    { goal = 1, minX = -66, maxX = 28, color = Color.new(90, 170, 230, 255) },
    { goal = 0, minX = -28, maxX = 66, color = Color.new(240, 160, 70, 255) },
}
local kSpawnHalfWidth = 30

IRCapture.setShots({
    { zoom = 1.0, x = 0, y = 0, label = "overview" },
    { zoom = 4.0, x = 0, y = 0, label = "gates" },
})

for _, check in ipairs({ "arrivals", "neighbours", "history_wrapped" }) do
    IRRun.expect(check)
end

dofile("scripts/steering_schema.lua")
local steeringSystems = {
    SteeringSteerSysId,
    SteeringHistorySysId,
    SteeringArrivalSysId,
    SteeringRestSysId,
}
-- A failed lookup returns 0, which is also a valid id, so only a repeat shows it.
local seenIds = {}
for _, id in ipairs(steeringSystems) do
    assert(not seenIds[id], "a steering system is missing from the generated registry")
    seenIds[id] = true
end

local function createFieldTowards(goal)
    local field = IRNav.createField(kField)
    -- Every cell of a new field is blocked until it has a cost.
    IRNav.setCost(field, kField.minX, kField.minY, kField.maxX, kField.maxY, 1)
    for _, box in ipairs(kObstacles) do
        IRNav.setCost(field, box.minX, box.minY, box.maxX, box.maxY, 0)
    end
    assert(IRNav.setGoal(field, goal.x, goal.y), "the goal is outside the field")
    assert(IRNav.rebuild(field), "the flow field did not build")
    return field
end

for index, goal in ipairs(kGoals) do
    local field = createFieldTowards(goal)
    -- The rest system swaps goals with `1 - goal`.
    assert(field == index - 1, "the two flow fields must have ids 0 and 1")
end

local function createBox(minX, minY, minZ, size, color)
    IREntity.createVoxelEntity(
        C_LocalTransform.new(vec3.new(minX, minY, minZ)),
        C_VoxelSetNew.new(size, color)
    )
end

for _, box in ipairs(kObstacles) do
    createBox(
        box.minX,
        box.minY,
        1 - kWallHeight,
        ivec3.new(box.maxX - box.minX, box.maxY - box.minY, kWallHeight),
        Color.new(110, 115, 130, 255)
    )
end
for _, goal in ipairs(kGoals) do
    createBox(goal.x - 8, goal.y - 8, 1, ivec3.new(16, 16, 1), goal.padColor)
end

math.randomseed(kPlacementSeed)
local function randomFreePosition(group)
    while true do
        local x = group.minX + math.random() * (group.maxX - group.minX)
        local y = (math.random() * 2 - 1) * kSpawnHalfWidth
        if IRNav.distance(group.goal, x, y) >= 0 then
            return vec3.new(x, y, 0.0)
        end
    end
end

for index = 1, kAgentCount do
    local group = kGroups[index % #kGroups + 1]
    local agent = IREntity.createVoxelEntity(
        C_LocalTransform.new(randomFreePosition(group)),
        C_VoxelSetNew.new(ivec3.new(1, 1, 1), group.color)
    )
    IREntity.addLuaComponent(agent, IRComponent.C_Velocity3D)
    IREntity.addLuaComponent(agent, IRComponent.Agent, { goal = group.goal })
    IREntity.addLuaComponent(agent, IRComponent.SpeedHistory)
    IRSpatial.setQueryable(agent)
end

-- Steering reads this update's world positions, so it follows PROPAGATE_TRANSFORM.
local voxelUpdate = IRPipeline.voxelUpdate()
local propagate = IRSystem.systemId(SystemName.PROPAGATE_TRANSFORM)
local update = {}
for _, id in ipairs(voxelUpdate) do
    table.insert(update, id)
    if id == propagate then
        table.insert(update, IRPipeline.system(SystemName.BUILD_SPATIAL_INDEX))
        for _, steeringId in ipairs(steeringSystems) do
            table.insert(update, steeringId)
        end
        table.insert(update, IRPipeline.system(SystemName.VELOCITY_3D))
    end
end
IRSystem.registerPipeline(IRTime.UPDATE, update)

local passed = {}
local function pass(check)
    passed[check] = true
    IRRun.pass(check)
end

-- An interpreted loop over every agent would outweigh the steering systems in a
-- profile, so each scan stops at the first row that settles its check.
local countersVerdict = IRSystem.registerSystem({
    name = "SteeringCountersVerdict",
    mode = "eval",
    components = {},
    reads = { IRComponent.Agent, IRComponent.SpeedHistory },
    tick = function(arch)
        for i = 0, arch.length - 1 do
            if passed.neighbours then
                break
            end
            if arch.Agent:at(i).neighbours > 0 then
                pass("neighbours")
            end
        end
        for i = 0, arch.length - 1 do
            if passed.history_wrapped then
                break
            end
            if arch.SpeedHistory:at(i).wraps > 0 then
                pass("history_wrapped")
            end
        end
    end,
})
local arrivalsVerdict = IRSystem.registerSystem({
    name = "SteeringArrivalsVerdict",
    mode = "eval",
    components = {},
    reads = { IRComponent.Arrived },
    tick = function(arch)
        if arch.length > 0 and not passed.arrivals then
            pass("arrivals")
        end
    end,
})

local render = IRPipeline.unlitWorld()
for _, id in ipairs(IRPipeline.present()) do
    table.insert(render, id)
end
table.insert(render, countersVerdict)
table.insert(render, arrivalsVerdict)
IRSystem.registerPipeline(IRTime.RENDER, render)
