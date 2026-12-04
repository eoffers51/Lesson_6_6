# main is the application: it exports nothing, so no INCLUDE_DIRS.
# board_pins.h and sensor.h sit next to the .c files and are found without one.
# esp_driver_gpio: gpio_config / rtc_gpio_*; esp_driver_uart: uart_wait_tx_idle_polling.
# esp_sleep.h and esp_random.h come from esp_hw_support, which every component gets.
idf_component_register(SRCS "main.c" "sensor_sim.c"
                       PRIV_REQUIRES logger_core esp_driver_gpio esp_driver_uart)
