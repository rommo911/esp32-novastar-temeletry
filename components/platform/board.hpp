// Pins and hardware variant, chosen in menuconfig ("Station hardware").
#pragma once
#include "driver/gpio.h"
#include "sdkconfig.h"

namespace board
{
    static constexpr const char *ID = CONFIG_STATION_BOARD_ID;

#ifdef CONFIG_STATION_MODEM_SIM800
    static constexpr bool SIM800 = true;
#else
    static constexpr bool SIM800 = false;
#endif
#ifdef CONFIG_STATION_PWRKEY_INVERTED
    static constexpr bool PWRKEY_INVERTED = true;
#else
    static constexpr bool PWRKEY_INVERTED = false;
#endif
#ifdef CONFIG_STATION_LED_RGB_ORDER
    static constexpr bool LED_RGB_ORDER = true;
#else
    static constexpr bool LED_RGB_ORDER = false;
#endif
#ifdef CONFIG_STATION_BOARD_CUSTOM
    static constexpr bool RELEASED = false; // no published firmware for custom wiring
#else
    static constexpr bool RELEASED = true;
#endif

    static constexpr int MODEM_TX = CONFIG_STATION_PIN_MODEM_TX;
    static constexpr int MODEM_RX = CONFIG_STATION_PIN_MODEM_RX;
    static constexpr int MODEM_ENABLE = CONFIG_STATION_PIN_MODEM_ENABLE;
    static constexpr int MODEM_PWRKEY = CONFIG_STATION_PIN_MODEM_PWRKEY;
    static constexpr int MODEM_DTR = CONFIG_STATION_PIN_MODEM_DTR;

    static constexpr gpio_num_t I2C_SDA = (gpio_num_t)CONFIG_STATION_PIN_SDA;
    static constexpr gpio_num_t I2C_SCL = (gpio_num_t)CONFIG_STATION_PIN_SCL;
    static constexpr gpio_num_t DHT = (gpio_num_t)CONFIG_STATION_PIN_DHT;
    static constexpr gpio_num_t BUZZER = (gpio_num_t)CONFIG_STATION_PIN_BUZZER;
    static constexpr gpio_num_t LED = (gpio_num_t)CONFIG_STATION_PIN_LED;
    static constexpr int LED_COUNT = CONFIG_STATION_LED_COUNT;
    static constexpr int STRIP = CONFIG_STATION_PIN_STRIP; // shows the same status
    static constexpr int STRIP_COUNT = CONFIG_STATION_STRIP_COUNT;
}
