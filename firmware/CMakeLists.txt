cmake_minimum_required(VERSION 3.22)

# Dura M3000 PCB832 revX3 target: ESP32-S3-WROOM-1-N8R2.
# Fitted module: 8 MB flash / 2 MB PSRAM; PSRAM remains disabled by policy.
# The CAD N4R2 entry was selected for its footprint, not fitted flash capacity.
if(NOT DEFINED SDKCONFIG_DEFAULTS)
    set(SDKCONFIG_DEFAULTS "sdkconfig.defaults")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(dura_m3000_firmware)

# IDF discovers component REQUIRES before sdkconfig is loaded. Wire the
# optional group targets here, after configuration, for the native profile.
if(CONFIG_DURA_RECIRC_GROUP)
    idf_component_get_property(group_lib dura_recirc COMPONENT_LIB)
    idf_component_get_property(board_lib dura_board COMPONENT_LIB)
    target_link_libraries(${group_lib} PRIVATE idf::esp_wifi idf::esp_timer
                          idf::esp_hw_support idf::nvs_flash idf::mbedtls idf::freertos)
    target_link_libraries(${board_lib} PRIVATE idf::dura_recirc)
endif()
