#include "rg_service.h"
#include "esp_now.h"
#include "esp_mac.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "nvs.h"
#include <stdatomic.h>
#include <string.h>

/* No callbacks into the meter from the high-priority Wi-Fi task. Queue is
 * allocated once and never freed, even if sleep/OTA stops the transport. */
typedef struct {uint8_t src[6];rg_frame f;uint64_t at;} event;
static QueueHandle_t rx;
static atomic_bool bound;
static esp_err_t (*wifi_mode)(bool);
static rg_t group;
static bool loaded,bad,storage_unknown,online,now_owned,wifi_owned,attempted;
static const uint8_t bcast[6]={255,255,255,255,255,255};
uint64_t rg_now(void){return (uint64_t)esp_timer_get_time()/1000;}
void rg_service_enable(esp_err_t (*wifi)(bool)){wifi_mode=wifi;atomic_store(&bound,true);}
rg_t *rg_service_state(void){return loaded?&group:NULL;}
bool rg_service_bad_record(void){return bad;}
bool rg_service_online(void){return online && !bad;}

/* All formatting and the per-window budget belong to the board task. The
 * Wi-Fi task only ORs sticky outcome bits; no second queue or packet copy. */
static atomic_uint rx_notes;
static uint32_t seen[PD_STAGES];
static const char *pair_role;
static const char *const stage_name[]={"window","match","confirm","member","origin-save","follower-save","nvs"};
static const char *const result_name[]={
    "open","close","timeout","local","sign-failed","offline","submit-ok","submit-failed",
    "queued","queue-full","stale","length-rejected","transport-rejected","destination-rejected",
    "source-rejected","phase-rejected","auth-rejected","group-rejected","role-rejected",
    "not-confirmed","valid","stored-valid","ok","failed","blocked","open-failed","set-failed","commit-failed"
};
_Static_assert(sizeof(stage_name)/sizeof(*stage_name)==PD_STAGES,"stage names");
_Static_assert(sizeof(result_name)/sizeof(*result_name)==PD_RESULTS && PD_RESULTS<=32,"result mask");
static void report(rg_pair_stage s,rg_pair_result r,esp_err_t rc){
    if(!pair_role || (seen[s] & (UINT32_C(1)<<r)))return;
    /* After origin commit a stored-peer CONFIRM can still elicit MEMBER,
     * but this diagnostic budget never extends the original deadline. */
    if(s!=PD_WINDOW && !group.phase && rg_now()>=group.close_at)return;
    seen[s]|=UINT32_C(1)<<r;
    if(rc==ESP_OK)ESP_LOGI("recirc_pair","role=%s event=%s-%s",pair_role,stage_name[s],result_name[r]);
    else ESP_LOGI("recirc_pair","role=%s event=%s-%s sdk=%d",pair_role,stage_name[s],result_name[r],(int)rc);
}
static void pair_diag(void *ctx,rg_pair_stage s,rg_pair_result r){
    (void)ctx;
    if(s==PD_WINDOW && r==PD_OPEN){
        atomic_exchange_explicit(&rx_notes,0,memory_order_relaxed);
        memset(seen,0,sizeof(seen));pair_role=group.record.role==RG_ORIGIN?"origin":"joiner";
    }
    report(s,r,ESP_OK);
    /* A committed origin may answer a lost MEMBER. A canceled, expired or
     * failed attempt, or a completed joiner, has no final reply to trace. */
    if(s==PD_WINDOW && r==PD_CLOSE && !(seen[PD_ORIGIN_SAVE] & (UINT32_C(1)<<PD_OK)))pair_role=NULL;
}
enum rx_result { RX_QUEUED,RX_FULL,RX_LENGTH,RX_TRANSPORT,RX_RESULTS };
static void rx_mark(unsigned type,enum rx_result result){
    if(type==RG_CONFIRM || type==RG_MEMBER){
        unsigned bit=(type==RG_MEMBER?RX_RESULTS:0)+result;
        atomic_fetch_or_explicit(&rx_notes,1u<<bit,memory_order_relaxed);
    }
}
static void rx_report(void){
    static const rg_pair_result result[RX_RESULTS]={PD_QUEUED,PD_QUEUE_FULL,PD_LENGTH,PD_TRANSPORT};
    if(!atomic_load_explicit(&rx_notes,memory_order_relaxed))return;
    unsigned bits=atomic_exchange_explicit(&rx_notes,0,memory_order_relaxed);
    for(unsigned i=0;i<2*RX_RESULTS;i++)if(bits&(1u<<i))
        report(i<RX_RESULTS?PD_CONFIRM:PD_MEMBER,result[i%RX_RESULTS],ESP_OK);
}
static void receive(const esp_now_recv_info_t *info,const uint8_t *data,int n){
    if(!info||!data||n<(int)(offsetof(rg_frame,type)+1)||memcmp(data,"RG\1",3))return;
    unsigned type=data[offsetof(rg_frame,type)];
    if(n!=(int)sizeof(rg_frame)){rx_mark(type,RX_LENGTH);return;}
    event e;memcpy(&e.f,data,sizeof(e.f));
    /* Only discovery and public key exchange use broadcast. */
    if(e.f.type<RG_OFFER || e.f.type>RG_ACK || ((e.f.type<=RG_REVEAL)!=(memcmp(info->des_addr,bcast,6)==0))){rx_mark(type,RX_TRANSPORT);return;}
    memcpy(e.src,info->src_addr,6);e.at=rg_now();
    rx_mark(type,xQueueSend(rx,&e,0)?RX_QUEUED:RX_FULL);
}
static bool install(void *ctx,const uint8_t *mac,const uint8_t *key){
    (void)ctx;if(!now_owned)return false;
    if(!key){esp_err_t e=esp_now_del_peer(mac);return e==ESP_OK||e==ESP_ERR_ESPNOW_NOT_FOUND;}
    /* IDF 6.0.2/S3 encrypts the LMK with the current PMK at install time.
     * Use the other half of this pair's secret HMAC output as its PMK. Set it
     * here for every add/modify, including restoration of each saved peer. */
    if(esp_now_set_pmk(key+16)!=ESP_OK)return false;
    esp_now_peer_info_t p={.ifidx=WIFI_IF_STA,.channel=1,.encrypt=true};memcpy(p.peer_addr,mac,6);memcpy(p.lmk,key,16);
    return (esp_now_is_peer_exist(mac)?esp_now_mod_peer(&p):esp_now_add_peer(&p))==ESP_OK;
}
static bool send_frame(void *ctx,const uint8_t *dest,const rg_frame*f){
    (void)ctx;bool up=rg_service_online();esp_err_t rc=up?esp_now_send(dest,(const uint8_t*)f,sizeof(*f)):ESP_OK;
    if(f->type==RG_CONFIRM || f->type==RG_MEMBER)
        report(f->type==RG_CONFIRM?PD_CONFIRM:PD_MEMBER,!up?PD_OFFLINE:rc==ESP_OK?PD_SUBMIT_OK:PD_SUBMIT_FAILED,rc);
    return up && rc==ESP_OK; /* submission, NOT a MAC or application acknowledgement */
}
static bool store(void *ctx,const rg_record*r){
    (void)ctx;
    /* An I/O error isn't evidence of an empty group. Only explicit clear
     * may replace a known corrupt record; never overwrite unread state. */
    bool pairing=group.phase==RG_COMPARE && r->role!=RG_NONE;
    if(storage_unknown || (bad && r->role!=RG_NONE)){if(pairing)report(PD_NVS,PD_BLOCKED,ESP_OK);return false;}
    nvs_handle_t h;esp_err_t e=nvs_open("recirc_grp",NVS_READWRITE,&h);
    if(e!=ESP_OK){if(pairing)report(PD_NVS,PD_OPEN_FAILED,e);return false;}
    e=nvs_set_blob(h,"members_v1",r,sizeof(*r));
    rg_pair_result step=PD_SET_FAILED;
    if(e==ESP_OK){e=nvs_commit(h);step=PD_COMMIT_FAILED;}nvs_close(h);
    if(e!=ESP_OK && pairing)report(PD_NVS,step,e);
    /* The previous on-flash value is not guaranteed after a write error.
     * Quarantine until boot reads the actual record; never guess or retry. */
    storage_unknown=bad=(e!=ESP_OK);return !bad;
}
bool rg_service_suspend(void){
    rx_report();
    if(loaded){rg_close(&group);memset(group.live,0,sizeof(group.live));}
    pair_role=NULL;
    /* Don't let ordinary polling restart the radio during failed teardown. */
    online=false;attempted=true;
    if(now_owned){if(esp_now_deinit()!=ESP_OK)return false;now_owned=false;}
    if(rx)xQueueReset(rx);
    if(wifi_owned){if(wifi_mode(false)!=ESP_OK)return false;wifi_owned=false;}
    attempted=false;
    return true;
}
bool rg_service_radio(void){
    if(!loaded||bad)return false;
    if(online)return true;
    if((now_owned||wifi_owned)&&!rg_service_suspend())return false;
    if(!rx)rx=xQueueCreate(12,sizeof(event));
    if(!rx)return false;
    wifi_owned=true;
    if(wifi_mode(true)!=ESP_OK || esp_now_init()!=ESP_OK)goto fail;
    now_owned=true;
    uint8_t pmk[16];if(!rg_random(pmk,sizeof(pmk))||esp_now_set_pmk(pmk)!=ESP_OK)goto fail;
    esp_now_peer_info_t b={.ifidx=WIFI_IF_STA,.channel=1};memcpy(b.peer_addr,bcast,6);
    if(esp_now_add_peer(&b)!=ESP_OK)goto fail;
    for(unsigned i=0;i<group.record.count;i++){rg_member*m=&group.record.member[i];uint8_t key[32];if(!rg_mac(m->key,32,"LMK",3,key)||!install(NULL,m->mac,key))goto fail;}
    if(esp_now_register_recv_cb(receive)!=ESP_OK)goto fail;
    online=true;return true;
fail:
    (void)rg_service_suspend();attempted=true;return false;
}
void rg_service_poll(bool (*ready)(void*),bool (*start)(void*)){
    if(!atomic_load(&bound))return;
    if(!loaded){uint8_t mac[6];if(esp_read_mac(mac,ESP_MAC_WIFI_STA)!=ESP_OK)return;
        rg_record r={0};nvs_handle_t h;esp_err_t e=nvs_open("recirc_grp",NVS_READONLY,&h);
        size_t n=sizeof(r);if(e==ESP_OK){e=nvs_get_blob(h,"members_v1",&r,&n);nvs_close(h);}
        storage_unknown=e!=ESP_OK && e!=ESP_ERR_NVS_NOT_FOUND && e!=ESP_ERR_NVS_INVALID_LENGTH;
        bad=e!=ESP_ERR_NVS_NOT_FOUND && (e!=ESP_OK||n!=sizeof(r)||!rg_valid(&r,mac));
        rg_ops ops={.store=store,.peer=install,.send=send_frame,.ready=ready,.start=start,.pair_diag=pair_diag};rg_init(&group,&ops,mac,bad?NULL:&r);loaded=true;
    }
    if(group.record.count && !online && !attempted){attempted=true;(void)rg_service_radio();}
    if(!online)return;
    if(bad){(void)rg_service_suspend();return;}
    rx_report();rg_tick(&group,rg_now());
    for(unsigned i=0;i<4&&!bad;i++){
        event e;if(!xQueueReceive(rx,&e,0))break;uint64_t now=rg_now();
        if(now-e.at<=250)rg_receive(&group,e.src,&e.f,sizeof(e.f),now);
        else if(e.f.type==RG_CONFIRM || e.f.type==RG_MEMBER)report(e.f.type==RG_CONFIRM?PD_CONFIRM:PD_MEMBER,PD_STALE,ESP_OK);
    }
    if(bad || (!group.record.count && !group.phase))(void)rg_service_suspend();
}
