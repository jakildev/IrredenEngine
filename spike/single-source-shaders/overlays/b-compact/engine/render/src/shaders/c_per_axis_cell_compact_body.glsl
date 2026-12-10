// Shared body of c_per_axis_cell_compact: compiled by OpenGL under the GLSL wrapper's
// resource declarations and by Metal inside the entry file's context struct.

// Per-axis canvas empty sentinel — mirror of
// c_resolve_per_axis_screen_depth.glsl's kEmptyDistanceEncoded.
const int kEmptyDistanceEncoded = 0x7FFFFFFF;

void main() {
    const ivec2 cell = ivec2(gl_GlobalInvocationID.xy);
    const ivec2 size = imageSize(perAxisDistances);
    if (cell.x >= size.x || cell.y >= size.y) {
        return;
    }

    const int rawDist = imageLoad(perAxisDistances, cell).x;
    if (rawDist >= kEmptyDistanceEncoded) {
        return; // empty cell — not drawn / not lit
    }

    // Append the cell's linear index in the SAME convention the scatter + the
    // compute stages recover it (ij = cell % size.x, cell / size.x), and bump the
    // instance count. The append slot is this cell's instance id.
    const uint slot = atomicAdd(drawArgs[1], 1u);
    compactedCells[slot] = uint(cell.y * size.x + cell.x);
}
