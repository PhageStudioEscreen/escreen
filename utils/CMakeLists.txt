# utils - LVGL bootstrap/transition helpers and shared fonts
pgs_core_inc(.)
pgs_core_src(pgs_input.c pgs_pointer.c pgs_wake.c pgs_lvgl_base.c pgs_paths.c pgs_transition.c mouse_cursor_icon.c)
pgs_core_src_glob("lv_font_*.c")
