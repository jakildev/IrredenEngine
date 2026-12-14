# Shrink-only baseline for engine components with no tracked C++ or Lua
# consumer outside the save inventory and generated binding/serializer surfaces.
# Each entry is C_Name|one-line reason. New entries require an owner decision.
set(IR_SAVE_INVENTORY_CONSUMER_ALLOWLIST
    "C_ChunkVisibleThisFrame|Public engine API retained pending an owner removal decision"
    "C_ControllableUnit|Public engine API retained pending an owner removal decision"
    "C_HitboxCircle|Public engine API retained pending an owner removal decision"
    "C_HitboxRect|Public engine API retained pending an owner removal decision"
    "C_MidiChannel|Public engine API retained pending an owner removal decision"
    "C_MidiMessageData|Public engine API retained pending an owner removal decision"
    "C_MidiMessageStatus|Public engine API retained pending an owner removal decision"
    "C_OverlapContactBatch|Deprecated public engine API retained pending an owner removal decision"
    "C_ProceduralAnimation|Public engine API retained pending an owner removal decision"
)
