idf_component_register(SRCS "RTClib.cpp" "RTC_DS1307.cpp" "RTC_DS3231.cpp" "Adafruit_I2CDevice.cpp"
                       INCLUDE_DIRS "."
                       REQUIRES arduino-esp32)
target_compile_options(${COMPONENT_LIB} PRIVATE -w) # third-party code
