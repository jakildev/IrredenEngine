#ifndef IRREDEN_WORLD_CHUNK_FIELD_DIMENSIONS_H
#define IRREDEN_WORLD_CHUNK_FIELD_DIMENSIONS_H

// Field-chunk dimensions shared by `ChunkedField2D` and its region files. A
// field chunk tiles 2D cell space; it is not a 3D voxel residency chunk.
// The `chunk_` file-name prefix places this header in the chunk-services
// layer, so the persistence header may include it.

namespace IRPrefab::Spatial {

constexpr int kFieldChunkEdge = 32;
constexpr int kFieldChunkCells = kFieldChunkEdge * kFieldChunkEdge;

} // namespace IRPrefab::Spatial

#endif /* IRREDEN_WORLD_CHUNK_FIELD_DIMENSIONS_H */
