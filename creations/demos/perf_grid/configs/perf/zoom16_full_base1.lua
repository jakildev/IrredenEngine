-- IRPerfGrid preset: zoom=16, subdivision_mode=full, voxel_render_subdivisions=1
-- Extreme-zoom / cull-audit config — stresses visibility-cull and
-- occlusion-grid rebuild at the edge of the trixel canvas zoom range.
-- Use when auditing render-cull or LOD behaviour at high zoom.
config = {
    subdivision_mode = "full",
    voxel_render_subdivisions = 1,
}

perf_grid = {
    zoom = 16,
}
