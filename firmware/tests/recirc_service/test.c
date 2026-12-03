/* Exercise the actual RX callback, polling service, and second real controller. */
#include "sdk.h"
#include "rg_service.h"
#include <assert.h>
#include <string.h>
#include <stdio.h>
static uint8_t self[]={2,1,2,3,4,5}, other[]={2,1,2,3,4,6};
static rg_t origin;static rg_record disk,staged,origin_disk;static bool exists,idle=true,wifi,now_up,hold_start,drop_member;
static int read_err,write_err,add_err,stop_err,writes,starts,init_calls,peers;
static uint64_t ms=1000;static recv_cb receive;static rg_frame held;
static uint8_t queue[12][256];static unsigned qn;static size_t item;
int64_t esp_timer_get_time(void){return ms*1000;}
esp_err_t esp_read_mac(uint8_t*m,int t){assert(t==ESP_MAC_WIFI_STA);memcpy(m,self,6);return ESP_OK;}
static esp_err_t wifi_mode(bool on){wifi=on;return ESP_OK;}
esp_err_t esp_now_init(void){assert(wifi&&!now_up);now_up=true;init_calls++;return ESP_OK;}
esp_err_t esp_now_deinit(void){if(stop_err)return ESP_FAIL;now_up=false;receive=NULL;peers=0;return ESP_OK;}
esp_err_t esp_now_set_pmk(const uint8_t*k){assert(now_up&&k);return ESP_OK;}
esp_err_t esp_now_register_recv_cb(recv_cb cb){receive=cb;return ESP_OK;}
esp_err_t esp_now_add_peer(const esp_now_peer_info_t*p){if(add_err)return ESP_FAIL;assert(p->channel==1&&p->ifidx==WIFI_IF_STA);assert(p->encrypt==(p->peer_addr[0]!=255));peers++;return ESP_OK;}
esp_err_t esp_now_mod_peer(const esp_now_peer_info_t*p){(void)p;assert(0);return ESP_FAIL;}
esp_err_t esp_now_del_peer(const uint8_t*m){(void)m;peers--;return ESP_OK;}
bool esp_now_is_peer_exist(const uint8_t*m){(void)m;return false;}
esp_err_t esp_now_send(const uint8_t*d,const uint8_t*f,size_t n){(void)d;assert(now_up);rg_frame tmp;assert(n==sizeof(tmp));memcpy(&tmp,f,n);rg_receive(&origin,self,&tmp,n,ms);return ESP_OK;}
esp_err_t nvs_open(const char*n,int mode,nvs_handle_t*h){assert(!strcmp(n,"recirc_grp"));*h=1;if(mode==NVS_READONLY&&!exists)return ESP_ERR_NVS_NOT_FOUND;return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t h,const char*k,void*p,size_t*n){assert(h==1&&!strcmp(k,"members_v1"));if(read_err)return read_err;assert(*n==sizeof(disk));memcpy(p,&disk,sizeof(disk));return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t h,const char*k,const void*p,size_t n){assert(h==1&&!strcmp(k,"members_v1")&&n==sizeof(disk));writes++;memcpy(&staged,p,n);return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t h){assert(h==1);if(write_err)return ESP_FAIL;disk=staged;exists=true;return ESP_OK;}
void nvs_close(nvs_handle_t h){assert(h==1);}
QueueHandle_t xQueueCreate(unsigned n,size_t z){assert(n==12&&z<=sizeof(queue[0]));item=z;return queue;}
int xQueueReset(QueueHandle_t q){assert(q==queue);qn=0;return 1;}
int xQueueSend(QueueHandle_t q,const void*p,unsigned t){assert(q==queue&&!t);if(qn==12)return 0;memcpy(queue[qn++],p,item);return 1;}
int xQueueReceive(QueueHandle_t q,void*p,unsigned t){assert(q==queue&&!t);if(!qn)return 0;memcpy(p,queue[0],item);memmove(queue,queue+1,--qn*sizeof(queue[0]));return 1;}
static bool ready(void*p){(void)p;return idle;}static bool start(void*p){(void)p;assert(idle);starts++;return true;}
static bool save_origin(void*p,const rg_record*r){(void)p;origin_disk=*r;return true;}
static bool peer(void*p,const uint8_t*m,const uint8_t*k){(void)p;(void)m;(void)k;return true;}
static bool emit(void*p,const uint8_t*d,const rg_frame*f){(void)p;if(f->type==RG_MEMBER&&drop_member)return true;if(f->type==RG_START&&hold_start){held=*f;return true;}if(receive){esp_now_recv_info_t info={.src_addr=other,.des_addr=(uint8_t*)d};receive(&info,(const uint8_t*)f,sizeof(*f));}return true;}
static void poll(void){rg_service_poll(ready,start);}
int main(int argc,char**argv){assert(argc==2);const char*mode=argv[1];rg_ops ops={.send=emit,.peer=peer,.store=save_origin,.ready=ready,.start=start};rg_init(&origin,&ops,other,NULL);
 if(!strcmp(mode,"corrupt")||!strcmp(mode,"read-error")){exists=true;if(!strcmp(mode,"read-error"))read_err=ESP_FAIL;}
 rg_service_enable(wifi_mode);poll();rg_t*g=rg_service_state();assert(g);
 if(exists){assert(rg_service_bad_record()&&!rg_service_radio());assert(!rg_create(g)&&writes==0);if(read_err){assert(!rg_clear(g)&&!writes);}else{assert(rg_clear(g)&&writes==1&&!rg_service_bad_record());}goto ok;}
 assert(!rg_service_bad_record()&&!wifi&&rg_create(&origin));
 add_err=1;assert(!rg_service_radio()&&!wifi&&!now_up);add_err=0;assert(rg_service_radio());
 assert(rg_open(g,ms)&&rg_open(&origin,ms));rg_tick(&origin,ms);poll();assert(g->found_count==1&&rg_choose(g,0,ms));poll();assert(g->phase==RG_COMPARE&&origin.phase==RG_COMPARE&&g->sas==origin.sas);
 rg_confirm(g,ms);assert(!exists&&!origin_disk.count);drop_member=true;rg_confirm(&origin,ms);assert(origin_disk.count==1&&!exists&&!starts);drop_member=false;
 if(!strcmp(mode,"lost-member"))assert(rg_open(&origin,ms));
 write_err=!strcmp(mode,"commit");ms+=300;poll();assert(!starts);
 if(write_err){assert(!g->record.role&&!exists&&g->save_error);assert(!starts&&!rg_service_online()&&!rg_service_radio());goto ok;}
 assert(disk.role==RG_FOLLOWER&&g->record.count==1);rg_close(&origin);ms+=500;rg_tick(&origin,ms);poll();assert(origin.live[0].status==RG_READY);
 hold_start=true;rg_fanout(&origin,ms);assert(held.type==RG_START&&origin.live[0].result==RG_PENDING);hold_start=false;
 if(!strcmp(mode,"interlock")){idle=false;poll();idle=true;emit(NULL,self,&held);poll();assert(!starts&&origin.live[0].result==RG_BUSY);}
 else if(!strcmp(mode,"lost-record")){rg_t reboot;rg_ops io=g->io;rg_init(&reboot,&io,self,NULL);rg_receive(&reboot,other,&held,sizeof(held),ms);assert(!reboot.record.role&&!starts);rg_init(&reboot,&io,self,&disk);rg_receive(&reboot,other,&held,sizeof(held),ms);assert(reboot.record.role==RG_FOLLOWER&&!starts);}
 else if(!strcmp(mode,"wrong-group")){/* An otherwise valid message must not cross a group boundary. */rg_frame wrong=held;wrong.gid[0]^=1;uint8_t tag[32];assert(rg_mac(origin_disk.member[0].key,32,&wrong,offsetof(rg_frame,tag),tag));memcpy(wrong.tag,tag,sizeof(wrong.tag));emit(NULL,self,&wrong);poll();assert(!starts);emit(NULL,self,&held);poll();assert(starts==1);}
 else if(!strcmp(mode,"suspend")){emit(NULL,self,&held);assert(qn==1);stop_err=1;assert(!rg_service_suspend()&&!rg_service_online());stop_err=0;unsigned before=init_calls;poll();assert(!rg_service_online()&&(unsigned)init_calls==before&&!starts);assert(rg_service_suspend()&&!qn&&!wifi);assert(rg_service_radio());emit(NULL,self,&held);poll();assert(!starts);}
 else if(!strcmp(mode,"queue-age")){emit(NULL,self,&held);ms+=251;poll();assert(!starts);}
 else {emit(NULL,self,&held);poll();assert(starts==1&&origin.live[0].result==RG_STARTED);emit(NULL,self,&held);poll();assert(starts==1);}
 ok:printf("PASS service/core %s\n",mode);return 0;}
