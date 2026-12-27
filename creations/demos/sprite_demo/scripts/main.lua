-- sprite_demo: C_Sprite / C_SpriteAnimation through the ir.sprite Lua table,
-- with one sprite per loop mode and a help sentence on each sprite.
--
-- Sheet layout: test_sprites.png (32x32, 2x2 grid, 16x16 cells)
--   frame 0 = red,  frame 1 = green,  frame 2 = blue,  frame 3 = yellow
--   anim "spin"        -- all 4 frames, 6fps  (sprites A and C)
--   anim "hold_red"    -- frame 0 only         (sprites B and D)
--   anim "hold_green"  -- frame 1 only         (unused)

local ASSET_DIR = "assets/sprite_demo"

-- Load the single test sheet (one entity holds C_SpriteSheet).
local sheet = ir.sprite.loadSheet("test_sprites", ASSET_DIR)
local anchorSheet = ir.sprite.loadSheet("test_anchor", ASSET_DIR)

-- The voxel reference at the same world position makes the default
-- bottom-center anchor visible in both screenshot layouts. Sprites draw over
-- voxels, so at both screenshot zooms no other sprite's quad may reach the
-- anchor sprite's box or the voxel's footprint under it: a quad over the
-- voxel hides part of the reference. A sprite's size is in game pixels and
-- does not follow camera zoom, while the offsets between sprites grow with
-- it, so zoom 1 is the tight case.
local anchorSprite = ir.sprite.create(anchorSheet, 0.0, 0.0, 2.0)
IRGui.setHelp(anchorSprite, "Anchor sprite: its bottom center sits on the voxel's world position.")

-- Three animated sprites, one per loop mode.
-- Sprite A: LOOP — spins through all 4 frames indefinitely. Keep it on the
-- x = y column: the sprite pass draws iso x mirrored against the voxel canvas,
-- so only there does the help probe's aim at its world position land on it.
local spriteA = ir.sprite.create(sheet, 12.0, 12.0, 2.0)
ir.sprite.playAnimation(spriteA, sheet, "spin", ir.sprite.LOOP, 1.0)
IRGui.setHelp(spriteA, "Looping sprite: plays the four colors in order, again and again.")

-- Sprite B: ONCE — holds on frame 0 (red), terminates after one play.
local spriteB = ir.sprite.create(sheet, 0.0, -8.0, 2.0)
ir.sprite.playAnimation(spriteB, sheet, "hold_red", ir.sprite.ONCE)
IRGui.setHelp(spriteB, "Held sprite: plays the one-frame red animation once and stays there.")

-- Sprite C: PING_PONG — uses 'spin' in PING_PONG mode so the back-and-forth
-- reversal across all 4 frames is apparent.
local spriteC = ir.sprite.create(sheet, 8.0, 0.0, 2.0)
ir.sprite.playAnimation(spriteC, sheet, "spin", ir.sprite.PING_PONG, 0.5)
IRGui.setHelp(spriteC, "Ping-pong sprite: runs the four colors forward, then back, at half speed.")

-- Blend pair, set apart from sprites A, B and C so no animated frame sits
-- under it. Sprite D holds on frame 0 (red, fully opaque). Sprite E
-- draws from test_half_alpha.png, whose every texel is (255, 255, 255, 128),
-- and is offset so it covers part of D and part of the bare background at
-- both screenshot zooms. A blended SPRITE_TO_SCREEN draw shows D through E;
-- a replacing draw shows flat white. A sprite's size is in game pixels and
-- does not follow camera zoom, while the offset between the two grows with
-- it, so they sit one world unit apart to keep overlapping at zoom 2.
local spriteD = ir.sprite.create(sheet, 0.0, 16.0, 2.0)
ir.sprite.playAnimation(spriteD, sheet, "hold_red", ir.sprite.ONCE)
IRGui.setHelp(spriteD, "Held sprite: opaque red, partly covered by the half-alpha sprite.")

local halfAlphaSheet = ir.sprite.loadSheet("test_half_alpha", ASSET_DIR)
local halfAlphaSprite = ir.sprite.create(halfAlphaSheet, 0.0, 15.0, 2.0)
IRGui.setHelp(halfAlphaSprite, "Half-alpha sprite: white at half opacity, so red shows through it.")
