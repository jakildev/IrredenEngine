-- IRPerfGrid preset: zoom=8, subdivision_mode=full, voxel_render_subdivisions=4
-- Heavy benchmark — 4x geometry subdivisions amplify voxel-to-trixel
-- throughput cost relative to the zoom1 baseline. Use for before/after
-- comparison on subdivision or voxel-upload optimisations.
config = {
    subdivision_mode = "full",
    voxel_render_subdivisions = 4,
}

perf_grid = {
    zoom = 8,
}
