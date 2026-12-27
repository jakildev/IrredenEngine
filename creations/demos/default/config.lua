
-- TODO: Break up settings into groups
local config_2kfullscreen = {
    -- WINDOW AND RENDER SETTINGS
    init_window_width = 2560,
    init_window_height = 1440,
    game_resolution_width = 2560,
    game_resolution_height = 1440,
    fit_mode = "stretch", -- WIP
    fullscreen = true,
    monitor_index = -1, -- -1 means "auto/default monitor"
    monitor_name = "", -- exact monitor name match takes priority over index
    subdivision_mode = "none", -- "none", "position", or "full"
    voxel_render_subdivisions = 1, -- effective subdivisions = base * zoom

    -- VIDEO CAPTURE SETTINGS
    video_capture_output_file = "capture.mp4",
    video_capture_fps = 60,
    video_capture_bitrate = 10000000,
    video_capture_audio_input_enabled = false,
    video_capture_audio_input_device_name = "",
    video_capture_audio_sample_rate = 48000,
    video_capture_audio_channels = 2,
    video_capture_audio_bitrate = 320000,
    video_capture_audio_mux_enabled = true,
    video_capture_audio_wav_enabled = true,
    video_capture_audio_sync_offset_ms = 0.0,
    screenshot_output_dir = "save_files/screenshots",
    start_updates_on_first_key_press = false,
    start_recording_on_first_key_press = false,
    profiling_enabled = true,
    gui_scale = 1, -- 1 = full res, higher = bigger GUI trixels
    gui_font = "builtin",
    gui_font_size = 12,
    -- false (default): the GUI composites at screen resolution with anti-aliased
    -- trixel edges. true: it composites into the game-resolution framebuffer and
    -- upscales with it (pixel art; wants gui_scale >= 2 to read as trixels).
    gui_pixelated = false,
    hovered_trixel_visible = true,
    -- END

}
local config_1080_windowed = {
    -- WINDOW AND RENDER SETTINGS
    init_window_width = 1920,
    init_window_height = 1080,
    game_resolution_width = 1920,
    game_resolution_height = 1080,
    fit_mode = "stretch", -- WIP
    fullscreen = false,
    monitor_index = -1, -- -1 means "auto/default monitor"
    monitor_name = "", -- exact monitor name match takes priority over index
    subdivision_mode = "full", -- "none", "position", or "full"
    voxel_render_subdivisions = 1, -- effective subdivisions = base * zoom

    -- VIDEO CAPTURE SETTINGS
    video_capture_output_file = "capture.mp4",
    video_capture_fps = 60,
    video_capture_bitrate = 10000000,
    video_capture_audio_input_enabled = false,
    video_capture_audio_input_device_name = "",
    video_capture_audio_sample_rate = 48000,
    video_capture_audio_channels = 2,
    video_capture_audio_bitrate = 320000,
    video_capture_audio_mux_enabled = true,
    video_capture_audio_wav_enabled = true,
    video_capture_audio_sync_offset_ms = 0.0,
    screenshot_output_dir = "save_files/screenshots",
    start_updates_on_first_key_press = false,
    start_recording_on_first_key_press = false,
    profiling_enabled = false,
    gui_scale = 1,
    gui_font = "builtin",
    gui_font_size = 12,
    hovered_trixel_visible = true,
    -- END

}

local config_1080_windowed_vertical = {
    -- WINDOW AND RENDER SETTINGS
    init_window_width = 1080,
    init_window_height = 1920,
    game_resolution_width = 1080,
    game_resolution_height = 1920,
    fit_mode = "stretch", -- WIP
    fullscreen = false,
    monitor_index = -1, -- -1 means "auto/default monitor"
    monitor_name = "", -- exact monitor name match takes priority over index
    subdivision_mode = "full", -- "none", "position", or "full"
    voxel_render_subdivisions = 1, -- effective subdivisions = base * zoom

    -- VIDEO CAPTURE SETTINGS
    video_capture_output_file = "capture.mp4",
    video_capture_fps = 60,
    video_capture_bitrate = 10000000,
    video_capture_audio_input_enabled = false,
    video_capture_audio_input_device_name = "",
    video_capture_audio_sample_rate = 48000,
    video_capture_audio_channels = 2,
    video_capture_audio_bitrate = 320000,
    video_capture_audio_mux_enabled = true,
    video_capture_audio_wav_enabled = true,
    video_capture_audio_sync_offset_ms = 0.0,
    screenshot_output_dir = "save_files/screenshots",
    start_updates_on_first_key_press = false,
    start_recording_on_first_key_press = false,
    profiling_enabled = false,
    gui_scale = 1,
    gui_font = "builtin",
    gui_font_size = 12,
    hovered_trixel_visible = true,
    -- END

}

config = config_1080_windowed
