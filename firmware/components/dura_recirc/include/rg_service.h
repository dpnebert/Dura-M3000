#pragma once
#include "rg.h"
#include "esp_err.h"
/* Bind once after OTA boot/cleanup. All other calls belong to the board task. */
void rg_service_enable(esp_err_t (*wifi)(bool));
void rg_service_poll(bool (*ready)(void*),bool (*start)(void*));
rg_t *rg_service_state(void);
bool rg_service_radio(void);
bool rg_service_online(void);
bool rg_service_suspend(void);
bool rg_service_bad_record(void);
uint64_t rg_now(void);
