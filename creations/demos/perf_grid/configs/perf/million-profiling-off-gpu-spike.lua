-- million-profiling-off.lua with a 200 ms GPU frame at report rows 100, 180
-- and 260 of a 300-frame profile, all inside its steady window.
dofile("configs/perf/million-profiling-off.lua")
config.metal_test_gpu_delay_ms = 200.0
config.metal_test_gpu_delay_first_frame = 100
config.metal_test_gpu_delay_frame_interval = 80
