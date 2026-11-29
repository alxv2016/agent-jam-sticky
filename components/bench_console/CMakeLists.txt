# bench_console is the bench's serial console on UART0: shot, key, speed, clean, sound, time and help, and the boot's
# "started by" line, with no screen of its own. It meets the shell only through app_hooks (APP_ARCHITECTURE §2).
idf_component_register(SRCS "bench_console.cpp" "sound_ab.cpp"
                       PRIV_REQUIRES app_hooks board chiptune design_tokens devices lvgl_display uart_line ui lvgl__lvgl
                                     esp_system freertos log heap)
