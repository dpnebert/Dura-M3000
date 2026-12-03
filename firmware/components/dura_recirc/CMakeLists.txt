set(recirc_sources)
if(CONFIG_DURA_RECIRC_GROUP)
    list(APPEND recirc_sources "rg.c" "rg_psa.c" "rg_service.c")
endif()
idf_component_register(SRCS ${recirc_sources} INCLUDE_DIRS "include"
    REQUIRES esp_wifi esp_timer esp_hw_support nvs_flash mbedtls freertos)
