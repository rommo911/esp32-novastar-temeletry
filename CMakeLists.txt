# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.16)

set(CMAKE_CXX_STANDARD 17)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Releases take their version from the tag; other builds from git
if(DEFINED ENV{FW_VERSION})
    set(PROJECT_VER "$ENV{FW_VERSION}")
endif()
# one dependency lock per chip
idf_build_set_property(DEPENDENCIES_LOCK "${CMAKE_CURRENT_LIST_DIR}/dependencies.lock.${IDF_TARGET}")

# ESP-IDF 6.1 headers and arduino-esp32 4.0.0 do not build with this as an error
idf_build_set_property(COMPILE_OPTIONS "-Wno-error=missing-field-initializers" APPEND)
# "Trim" the build. Include the minimal set of components, main, and anything it depends on.
idf_build_set_property(MINIMAL_BUILD ON)
project(weather-station)

# ESP-IDF 6.1.1: esp_https_ota.h includes a header of a component it does not require
idf_component_get_property(ota_lib esp_https_ota COMPONENT_LIB)
idf_component_get_property(bootloader_dir bootloader_support COMPONENT_DIR)
target_include_directories(${ota_lib} PUBLIC ${bootloader_dir}/include)
