-- Pins the GUI text scale, which otherwise follows the display's content
-- scale, so a layout run means the same thing on every host. Text at the
-- largest scale needs the larger window to leave room for option rows.
config = {
    gui_text_scale = 4,
    init_window_width = 2560,
    init_window_height = 2160,
    game_resolution_width = 2560,
    game_resolution_height = 2160,
}
