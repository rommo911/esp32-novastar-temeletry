# Board, settings and connectivity layer: everything below the application.
idf_component_register(
    SRCS "config.cpp" "diag.cpp" "modem.cpp" "probe.cpp" "net.cpp" "portal.cpp" "rtc_chip.cpp"
    INCLUDE_DIRS "."
    REQUIRES rtclib arduino-esp32 esp_modem bblanchon__arduinojson
    PRIV_REQUIRES lwip esp_netif esp_event esp_driver_gpio nvs_flash
)
