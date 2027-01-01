local entity = IREntity.creatVoxelEntity()
IRRendr.setCameraZoom(entity)
local Key = IRInput.Key
print(Key.ESCAPEE)
local input = IRInput
local chained = input.Key
print(chained.ESCAPEF)
do
    local Key = IREntity.createVoxelEntity()
    print(Key.notAnEngineField)
end
print(vec3.new(1, 2, 3).w)
IREntity.createFixtureEntity()
