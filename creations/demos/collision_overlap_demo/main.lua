-- Two independent lanes show overlap callbacks and collision response.
local PLAYER = 16     -- 1 << 4
local ENEMY = 32      -- 1 << 5
local PROJECTILE = 64 -- 1 << 6
local PICKUP = 128    -- 1 << 7
local ARENA = 256     -- 1 << 8
local RESPONSE = 512  -- 1 << 9

local function body(x, y, z, sx, sy, sz, layer, collidesWith, solid, vx, vy, vz, color)
    return IREntity.spawnVisibleCollidable(
        vec3.new(x, y, z),
        ivec3.new(sx, sy, sz),
        layer,
        collidesWith,
        solid,
        vec3.new(vx, vy, vz),
        color
    )
end

local floorColor = Color.new(58, 68, 82, 255)
local wallColor = Color.new(104, 116, 138, 255)
local enemyColor = Color.new(224, 92, 86, 255)
local projectileColor = Color.new(70, 205, 232, 255)
local overlapColor = Color.new(255, 218, 72, 255)
local responseColor = Color.new(154, 106, 230, 255)
local obstacleColor = Color.new(236, 150, 72, 255)

IREntity.spawnVisibleBody(vec3.new(0, 0, 2), ivec3.new(32, 22, 1), floorColor)

body(-9, 2, 0, 3, 3, 2, PLAYER, PICKUP, true, 0, 0, 0, Color.new(80, 150, 245, 255))
body(-7.25, 2, 0, 2, 2, 2, PICKUP, PLAYER, true, 0, 0, 0, Color.new(100, 230, 138, 255))

body(0, -6, 0, 4, 4, 2, ENEMY, PROJECTILE, true, 0, 0, 0, enemyColor)
local projectile = IREntity.spawnVisibleBoundedMover(
    vec3.new(-8, -6, 0),
    ivec3.new(2, 2, 2),
    PROJECTILE,
    ENEMY,
    vec3.new(8, 0, 0),
    projectileColor,
    overlapColor,
    -12,
    12
)
body(-14, -6, 0, 2, 8, 4, ARENA, 0, true, 0, 0, 0, wallColor)
body(14, -6, 0, 2, 8, 4, ARENA, 0, true, 0, 0, 0, wallColor)

IREntity.spawnVisibleResponseBody(
    vec3.new(-6, 7, 0),
    ivec3.new(3, 3, 3),
    RESPONSE,
    ARENA,
    vec3.new(12, 0, 0),
    responseColor,
    0.0
)
body(4, 7, 0, 4, 8, 4, ARENA, 0, true, 0, 0, 0, obstacleColor)

IRRender.setCameraZoom(4)

IRCollision.onOverlapEnter(PICKUP, PLAYER, function(pickup, player)
    print("OVERLAP_DEMO PICKUP pickup=" .. pickup .. " player=" .. player)
end)
IRCollision.onOverlapEnter(PROJECTILE, ENEMY, function(projectile, enemy)
    IREntity.setOverlapActive(projectile, true)
    print("OVERLAP_DEMO HIT projectile=" .. projectile .. " enemy=" .. enemy)
end)
IRCollision.onOverlapExit(PROJECTILE, ENEMY, function(projectile, enemy)
    IREntity.setOverlapActive(projectile, false)
    print("OVERLAP_DEMO MISS projectile=" .. projectile .. " enemy=" .. enemy)
end)
