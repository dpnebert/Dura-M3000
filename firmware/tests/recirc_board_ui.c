/* Standalone board integration harness, assembled by verify_recirc_board.py.
 * Real board UI, framebuffer, meter and group operations; no hardware I/O. */
#define main safety_fixture_main
#include "safe_output.c"
#undef main
#include "rg_service.h"
#include "volume_config.h"
static portMUX_TYPE s_ui_snapshot_mux;
static bool s_sleep_requested, s_sleep_recovery_pending;
static bool field_power = true;
static bool dura_board_ext_power_present(void) { return field_power; }
#include "board_home_volume.inc"
#include "rg_board_paths.inc"

static rg_t group;
static bool corrupt, fail_store;
static unsigned sends;
static const uint8_t self[6] = {2,1,2,3,4,5};
uint64_t rg_now(void) { return 1000; }
rg_t *rg_service_state(void) { return &group; }
bool rg_service_radio(void) { return !corrupt; }
bool rg_service_online(void) { return !corrupt; }
bool rg_service_bad_record(void) { return corrupt; }
static bool store(void *ctx,const rg_record *r) { if (fail_store) return false; corrupt=false;return rg_valid(r,self); }
static bool peer(void *ctx,const uint8_t *m,const uint8_t *k) { return true; }
static bool send_frame(void *ctx,const uint8_t *m,const rg_frame *f) { if (f->type==RG_START) sends++; return true; }
static void key(dura_button_t b) { dura_board_handle_button(b); }
static void screen(const char *expected) {
    rendered_text[0]=0; CHECK(dura_board_render_debug_screen()==ESP_OK);
    CHECK(strstr(rendered_text,expected));
    for (char *s=strtok(rendered_text,"\n"); s; s=strtok(NULL,"\n")) {
        if(legacy_text_width(&dura_font_ui_small,s)>128) fprintf(stderr,"wide line: %s\n",s);
        CHECK(legacy_text_width(&dura_font_ui_small,s)<=128);
    }
    for(unsigned i=0;i<4;i++) CHECK(legacy_text_width(&dura_font_ui_small,labels[i])<=31);
}
int main(void) {
    fresh();s_provisioning_qr_dismissed=true;
    rg_ops ops={.store=store,.peer=peer,.send=send_frame};rg_init(&group,&ops,self,NULL);
    s_ui_screen=DURA_UI_SETUP;s_ui_setup_item=next_setup_item(5);screen("RECIRC Group");
    key(DURA_BUTTON_SELECT);screen("Not paired");
    s_queued_key=true;key(DURA_BUTTON_DOWN);CHECK(!group.record.role);s_queued_key=false;
    key(DURA_BUTTON_SELECT);screen("Searching");
    group.found_count=2;group.found[1].gid[3]=42;
    key(DURA_BUTTON_DOWN);screen("Group 000042");key(DURA_BUTTON_SELECT);CHECK(group.phase==RG_WAIT_KEY);
    screen("Waiting for origin");key(DURA_BUTTON_UP);CHECK(!group.phase);
    key(DURA_BUTTON_DOWN);screen("select Join");CHECK(group.record.role==RG_ORIGIN);
    group.phase=RG_COMPARE;group.sas=17;group.candidate.mac[0]=4;group.candidate.key[0]=1;
    screen("000017");s_queued_key=true;key(DURA_BUTTON_BACK);CHECK(!group.confirmed);s_queued_key=false;
    group.remote_confirmed=true;key(DURA_BUTTON_BACK);screen("Peer added");key(DURA_BUTTON_UP);screen("2 meters total");
    key(DURA_BUTTON_SELECT);screen("Peer 1 of 1");key(DURA_BUTTON_SELECT);screen("Remove this peer?");
    key(DURA_BUTTON_UP);CHECK(group.record.count==1);key(DURA_BUTTON_UP);key(DURA_BUTTON_UP);key(DURA_BUTTON_UP);
    CHECK(remote_recirc_ready(NULL)); physical_tick(true); physical_tick(true);
    CHECK(s_ui_screen==DURA_UI_MAIN_MENU && !sends); physical_tick(false);
    s_ota_active=true;CHECK(!start_external_recirc(NULL));s_ota_active=false;
    field_power=false;CHECK(!remote_recirc_ready(NULL));CHECK(!start_external_recirc(NULL));
    physical_tick(true);CHECK(s_ui_screen==DURA_UI_MAIN_MENU && !sends);physical_tick(false);field_power=true;
    s_sleep_requested=true;CHECK(!remote_recirc_ready(NULL));s_sleep_requested=false;
    s_sleep_recovery_pending=true;CHECK(!start_external_recirc(NULL));s_sleep_recovery_pending=false;
    s_ui_screen=DURA_UI_MANUAL;CHECK(!start_external_recirc(NULL));s_ui_screen=DURA_UI_MAIN_MENU;
    CHECK(dura_meter_set_fault(7)==ESP_OK);CHECK(!remote_recirc_ready(NULL));CHECK(dura_meter_clear_fault()==ESP_OK);
    s_ui_recirc_amount_gal=7.5f;CHECK(start_external_recirc(NULL));CHECK(sends==0 && s_ui_batch_amount==7.5f);
    CHECK(!start_external_recirc(NULL));key(DURA_BUTTON_UP);key(DURA_BUTTON_UP);
    group.live[0].valid_until=2000;group.live[0].status=RG_READY;group.live[0].ticket[0]=1;
    physical_tick(true);physical_tick(true);CHECK(sends==1 && s_group_run);screen("Waiting");
    group.live[0].result=RG_NO_ACK;screen("No ACK");group.live[0].result=RG_BUSY;screen("Busy");
    group.live[0].result=RG_UNAVAILABLE;screen("Offline");group.live[0].result=RG_STARTED;screen("Started");
    key(DURA_BUTTON_SELECT);CHECK(snap().batch_mode==DURA_BATCH_PAUSED);key(DURA_BUTTON_BACK);CHECK(snap().batch_mode==DURA_BATCH_RUNNING);
    key(DURA_BUTTON_DOWN);CHECK(!s_group_results);key(DURA_BUTTON_UP);key(DURA_BUTTON_UP);
    s_ui_screen=DURA_UI_SETUP;s_ui_setup_item=GROUP_SETUP_ITEM;key(DURA_BUTTON_SELECT);key(DURA_BUTTON_SELECT);
    key(DURA_BUTTON_SELECT);fail_store=true;key(DURA_BUTTON_BACK);CHECK(group.record.count==1);fail_store=false;
    key(DURA_BUTTON_BACK);screen("1 meter total");key(DURA_BUTTON_BACK);screen("Reset RECIRC group?");key(DURA_BUTTON_BACK);CHECK(!group.record.role);
    corrupt=true;screen("Invalid group record");key(DURA_BUTTON_DOWN);CHECK(!group.record.role);key(DURA_BUTTON_BACK);key(DURA_BUTTON_BACK);CHECK(!corrupt);
    puts("PASS group UI, geometry, admission, physical-only fanout, live controls and recovery");return 0;
}
