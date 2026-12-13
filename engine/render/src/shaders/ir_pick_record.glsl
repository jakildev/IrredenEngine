struct PickRecord {
    uvec2 entityId;
    float depth;
    float gatherDepth;
    uvec2 scatterEntityId;
    float scatterDepth;
    uint scatterOwner;
};

void gatherPick(inout PickRecord pick, uvec2 id, float depth, float alpha) {
    if (alpha >= 0.1) {
        pick.gatherDepth = min(pick.gatherDepth, depth);
        if (depth <= pick.depth && any(notEqual(id, uvec2(0)))) {
            pick.entityId = id;
            pick.depth = depth;
        }
    }
}

void scatterPick(inout PickRecord pick, uvec2 id, float depth, int mode) {
    if (mode == 0) {
        pick.scatterOwner = any(notEqual(id, uvec2(0))) ? 1u : 0u;
        pick.scatterEntityId = id;
        pick.scatterDepth = depth;
    } else if (pick.scatterOwner != 0u &&
               ((mode == 1 && floatBitsToUint(depth) == floatBitsToUint(pick.scatterDepth)) ||
                (mode == 2 && pick.scatterDepth <= pick.gatherDepth))) {
        pick.entityId = pick.scatterEntityId;
        pick.depth = pick.scatterDepth;
    }
}
