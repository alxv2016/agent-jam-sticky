# power_leave is how the board leaves — deep sleep or power-off — kept apart from the agent deck, whose Power button uses it, so any
# feature can leave the same way without including another's header (APP_ARCHITECTURE §2, E4). The caller passes the frame the glass
# keeps (STICKY_HARDWARE_SPECS §5.3).
idf_component_register(SRCS "power_leave.cpp"
                       INCLUDE_DIRS "include"
                       REQUIRES lvgl__lvgl
                       PRIV_REQUIRES board devices lvgl_display router freertos log)
