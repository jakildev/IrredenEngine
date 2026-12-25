#ifndef IR_VOXEL_CONTACT_AO_INCLUDED
#define IR_VOXEL_CONTACT_AO_INCLUDED

// Contact ambient occlusion between voxel faces: the world-occupancy grid
// addressing, the per-contact step, and the overflow entry's AO carrier. Both
// face lanes (the per-axis store and the overflow list) read one definition, so
// a face keeps its level when it changes lane. Resource-free and shared: a Metal
// file includes it as "../ir_voxel_contact_ao.glsl".

// The grid is a 256^3 window centred on its world origin cell
// (kMaxLightOcclusionGridSideVoxels).
bool voxelContactGridCovers(ivec3 cell, ivec3 gridOrigin) {
    const ivec3 local = cell - gridOrigin;
    return local.x >= -128 && local.y >= -128 && local.z >= -128 &&
           local.x < 128 && local.y < 128 && local.z < 128;
}

// Bit address of a covered cell: word at `>> 5u`, bit at `& 31u`.
uint voxelContactGridBit(ivec3 cell, ivec3 gridOrigin) {
    const uvec3 local = uvec3(cell - gridOrigin + ivec3(128));
    return (local.z * 256u + local.y) * 256u + local.x;
}

// The voxel whose perpendicular face shares the receiver's `tangent` edge: one
// step beyond both the receiver normal and the signed tangent. A face origin
// uses the positive-axis corner convention, so a positive outward normal is
// already in it.
vec3 voxelContactOwnerCell(vec3 receiverOrigin, ivec3 receiverOutward, ivec3 tangent) {
    return receiverOrigin + vec3(min(receiverOutward, ivec3(0)) + tangent);
}

// Every contact has the same geometry: face centres half a voxel apart along the
// receiver normal and along the tangent. Facing 1/4 over squared distance 1/2,
// times the range weight (1 - (1/2)/4)^2, is exactly 49/128.
float voxelContactOcclusion(uint contacts) {
    return float(contacts) * 0.3828125;
}

// AO averages the four in-plane directions.
float voxelContactAO(uint contacts) {
    return 1.0 - voxelContactOcclusion(contacts) * 0.25;
}

// Overflow word 3 carries a 28-bit voxel-pool index and, in its top four bits,
// the entry's contact count (0-4). The count is exact where a quantized AO
// factor would differ from the store lane's level. The configured maximum pool
// has fewer than 2^28 entries; the CPU asserts that bound beside
// VoxelPoolConfig::kMaxEdge.
uint packOverflowVoxelContacts(uint voxelIndex, uint contacts) {
    return (voxelIndex & 0x0FFFFFFFu) | (contacts << 28u);
}
uint overflowVoxelIndex(uint word) {
    return word & 0x0FFFFFFFu;
}
float overflowAO(uint word) {
    return voxelContactAO(word >> 28u);
}

#endif
