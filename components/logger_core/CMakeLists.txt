# Pure logic: no REQUIRES, so driver/ headers (esp_driver_*) are not on the include path.
# ESP-IDF still adds its common components to every component (freertos, esp_hw_support,
# log, esp_common, ...), so this build would NOT stop an esp_* or FreeRTOS include.
# The host build in test/host (plain gcc, only this include dir) is what enforces "no hardware".
idf_component_register(SRCS "logger_core.c" "logger_wake.c" "logger_input.c"
                       INCLUDE_DIRS "include")
