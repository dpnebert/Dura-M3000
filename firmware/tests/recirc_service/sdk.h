/* Host-only API boundary; the service and controller compile unchanged. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef int esp_err_t;
typedef unsigned nvs_handle_t;
typedef void *QueueHandle_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_ESPNOW_NOT_FOUND, ESP_ERR_NVS_NOT_FOUND, ESP_ERR_NVS_INVALID_LENGTH, WIFI_IF_STA, ESP_MAC_WIFI_STA, NVS_READONLY, NVS_READWRITE };
typedef struct { uint8_t *src_addr,*des_addr; } esp_now_recv_info_t;
typedef struct { int ifidx,channel;bool encrypt;uint8_t peer_addr[6],lmk[16]; } esp_now_peer_info_t;
typedef void (*recv_cb)(const esp_now_recv_info_t*,const uint8_t*,int);
esp_err_t esp_read_mac(uint8_t*,int);int64_t esp_timer_get_time(void);
esp_err_t esp_now_init(void),esp_now_deinit(void),esp_now_set_pmk(const uint8_t*),esp_now_register_recv_cb(recv_cb);
esp_err_t esp_now_add_peer(const esp_now_peer_info_t*),esp_now_mod_peer(const esp_now_peer_info_t*),esp_now_del_peer(const uint8_t*);
bool esp_now_is_peer_exist(const uint8_t*);esp_err_t esp_now_send(const uint8_t*,const uint8_t*,size_t);
esp_err_t nvs_open(const char*,int,nvs_handle_t*),nvs_get_blob(nvs_handle_t,const char*,void*,size_t*),nvs_set_blob(nvs_handle_t,const char*,const void*,size_t),nvs_commit(nvs_handle_t);void nvs_close(nvs_handle_t);
QueueHandle_t xQueueCreate(unsigned,size_t);int xQueueReset(QueueHandle_t),xQueueSend(QueueHandle_t,const void*,unsigned),xQueueReceive(QueueHandle_t,void*,unsigned);
