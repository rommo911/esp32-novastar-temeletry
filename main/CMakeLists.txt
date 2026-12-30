idf_component_register(
    SRCS "main.cpp" "apds9900.cpp" "novastar.cpp" "uplink.cpp" "updater.cpp" "remote.cpp"
         "calibration.cpp" "dht.cpp" "sht3x.cpp" "clock.cpp" "indicator.cpp" "ble.cpp"
    INCLUDE_DIRS "."
    REQUIRES platform arduino-esp32
    PRIV_REQUIRES bt mqtt mbedtls esp_http_client esp_https_ota app_update esp_app_format
                  esp_netif esp_event esp_system esp_driver_gpio bblanchon__arduinojson
)
