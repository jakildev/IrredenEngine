struct PickRecord {
    uvec2 entityId;
    float depth;
    float gatherDepth;
    uvec2 scatterEntityId;
    uint scatterDepthBits;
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

// Both contenders pass through the OpenGL framebuffer's unsigned normalized D24 conversion.
uint pickDepth24(float depth) {
    return uint(floor(double(clamp(depth, 0.0, 1.0)) * 16777215.0lf + 0.5lf));
}

bool replayScatterWins(float scatterDepth, float gatherDepth) {
    return scatterDepth < 1.0 && pickDepth24(scatterDepth) <= pickDepth24(gatherDepth);
}

void scatterPick(inout PickRecord pick, uvec2 id, float depth, int mode) {
    if (mode == 0) {
        pick.scatterOwner = any(notEqual(id, uvec2(0))) ? 1u : 0u;
        pick.scatterEntityId = id;
        pick.scatterDepthBits = floatBitsToUint(depth);
        return;
    }

    const float scatterDepth = uintBitsToFloat(pick.scatterDepthBits);
    if (mode == 1 && pick.scatterOwner != 0u && floatBitsToUint(depth) == floatBitsToUint(scatterDepth)) {
        pick.entityId = pick.scatterEntityId;
        pick.depth = scatterDepth;
    } else if (mode == 2 && any(notEqual(id, uvec2(0))) && replayScatterWins(scatterDepth, pick.gatherDepth)) {
        // Scatter drew first and retains an equal-depth pixel under LESS.
        pick.entityId = id;
        pick.depth = scatterDepth;
    }
}
