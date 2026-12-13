struct PickRecord {
    uint2 entityId;
    float depth;
    float gatherDepth;
    uint2 scatterEntityId;
    atomic_uint scatterDepthBits;
    uint scatterOwner;
};

static void gatherPick(device PickRecord &pick, uint2 id, float depth, float alpha) {
    if (alpha >= 0.1f) {
        pick.gatherDepth = min(pick.gatherDepth, depth);
        if (depth <= pick.depth && any(id != uint2(0))) {
            pick.entityId = id;
            pick.depth = depth;
        }
    }
}

static bool replayScatterWins(float scatterDepth, float gatherDepth) {
    return scatterDepth < 1.0f && scatterDepth <= gatherDepth;
}

static void scatterPick(device PickRecord &pick, uint2 id, float depth, int mode) {
    if (mode == 0) {
        pick.scatterOwner = any(id != uint2(0)) ? 1u : 0u;
        pick.scatterEntityId = id;
        atomic_store_explicit(&pick.scatterDepthBits, as_type<uint>(depth), memory_order_relaxed);
        return;
    }

    const float scatterDepth = as_type<float>(
        atomic_load_explicit(&pick.scatterDepthBits, memory_order_relaxed));
    if (mode == 1 && pick.scatterOwner != 0u && as_type<uint>(depth) == as_type<uint>(scatterDepth)) {
        pick.entityId = pick.scatterEntityId;
        pick.depth = scatterDepth;
    } else if (mode == 2 && any(id != uint2(0)) && replayScatterWins(scatterDepth, pick.gatherDepth)) {
        // Scatter drew first and retains an equal-depth pixel under LESS.
        pick.entityId = id;
        pick.depth = scatterDepth;
    }
}
