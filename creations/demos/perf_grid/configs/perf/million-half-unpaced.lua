-- The million scene with a fixed CPU delay that brings CPU work to about half
-- the GPU frame. The three million-half presets share one delay.
dofile("configs/perf/million-frames-in-flight-1-unpaced.lua")
config.input_latency_test_delay_ms = 5.3
