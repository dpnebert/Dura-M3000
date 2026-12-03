#include "rg.h"
#include <string.h>

static const uint8_t broadcast[6]={255,255,255,255,255,255};
static void note(rg_t *g,rg_pair_stage s,rg_pair_result r){if(g->io.pair_diag)g->io.pair_diag(g->io.ctx,s,r);}
/* Only the final two pairing messages are in diagnostic scope. */
static void frame_note(rg_t *g,const rg_frame *f,rg_pair_result r){
    if(f->type==RG_CONFIRM)note(g,PD_CONFIRM,r);
    else if(f->type==RG_MEMBER)note(g,PD_MEMBER,r);
}
static bool zero(const uint8_t *p,size_t n){uint8_t v=0;while(n--) v|=*p++;return !v;}
static bool same(const uint8_t *a,const uint8_t *b,size_t n){uint8_t v=0;while(n--)v|=*a++ ^ *b++;return !v;}
static bool unicast(const uint8_t *a){return !(a[0]&1) && !zero(a,6);}
static void wipe(void *p,size_t n){volatile uint8_t *v=p;while(n--)*v++=0;}
static unsigned number(const uint8_t *x){return ((uint32_t)x[0]<<24 | (uint32_t)x[1]<<16 | (uint32_t)x[2]<<8 | x[3])%1000000;}
unsigned rg_code(const uint8_t gid[8]){return number(gid);}
static void checksum(const rg_record *r,uint8_t out[4]){
    const uint8_t *p=(const uint8_t*)r;uint32_t c=~0u;
    for(size_t i=0;i<offsetof(rg_record,crc);i++){c^=p[i];for(int j=0;j<8;j++) c=(c>>1)^(0xedb88320u & -(c&1u));}
    for(unsigned i=0;i<4;i++)out[i]=(uint8_t)(~c>>(8*i));
}
bool rg_valid(const rg_record *r,const uint8_t self[6]){
    uint8_t sum[4];checksum(r,sum);
    if(r->version!=1 || !unicast(self) || !same(self,r->self,6) || !same(r->crc,sum,4) || r->count>RG_MAX || r->role>RG_FOLLOWER ||
       (r->role==RG_NONE && (r->count || !zero(r->gid,8))) || (r->role && zero(r->gid,8)) || (r->role==RG_FOLLOWER && r->count!=1))return false;
    for(unsigned i=0;i<RG_MAX;i++){
        const rg_member *m=&r->member[i];
        if(i>=r->count){if(!zero((const uint8_t*)m,sizeof(*m)))return false;continue;}
        if(!unicast(m->mac)||same(m->mac,self,6)||zero(m->key,32))return false;
        for(unsigned j=0;j<i;j++)if(same(m->mac,r->member[j].mac,6))return false;
    }return true;
}
void rg_init(rg_t*g,const rg_ops*io,const uint8_t mac[6],const rg_record*r){
    memset(g,0,sizeof(*g));g->io=*io;memcpy(g->mac,mac,6);if(r && rg_valid(r,mac))g->record=*r;
}
static bool save(rg_t*g,rg_record *r){r->version=1;memcpy(r->self,g->mac,6);checksum(r,r->crc);
    bool ok=rg_valid(r,g->mac)&&g->io.store(g->io.ctx,r);g->save_error=!ok;if(ok)g->record=*r;return ok;
}
static int member(const rg_t*g,const uint8_t *m){for(unsigned i=0;i<g->record.count;i++)if(same(g->record.member[i].mac,m,6))return (int)i;return -1;}
void rg_close(rg_t*g){
    if(g->phase)note(g,PD_WINDOW,PD_CLOSE);
    if(unicast(g->candidate.mac)&&member(g,g->candidate.mac)<0)g->io.peer(g->io.ctx,g->candidate.mac,NULL);
    if(g->eph)rg_destroy(g->eph);
    g->eph=0;g->phase=RG_CLOSED;g->found_count=0;g->confirmed=g->remote_confirmed=false;g->sas=0;wipe(&g->candidate,sizeof(g->candidate));
}
bool rg_create(rg_t*g){rg_record r={.role=RG_ORIGIN};return !g->record.role && !g->phase && rg_random(r.gid,8)&&save(g,&r);}
bool rg_remove(rg_t*g,unsigned i){
    rg_record r=g->record;if(r.role!=RG_ORIGIN||i>=r.count||g->phase)return false;
    uint8_t old[6];memcpy(old,r.member[i].mac,6);r.count--;r.member[i]=r.member[r.count];memset(&r.member[r.count],0,sizeof(rg_member));
    if(!save(g,&r))return false;
    g->io.peer(g->io.ctx,old,NULL);memset(g->live,0,sizeof(g->live));return true;
}
bool rg_clear(rg_t*g){rg_close(g);rg_record old=g->record,r={0};if(!save(g,&r))return false;
    for(unsigned i=0;i<old.count;i++)g->io.peer(g->io.ctx,old.member[i].mac,NULL);
    memset(g->live,0,sizeof(g->live));return true;
}
bool rg_open(rg_t*g,uint64_t now){if(g->phase||g->record.role==RG_FOLLOWER||g->record.count>=RG_MAX)return false;
    if(!rg_ephemeral(&g->eph,g->pub))return false;
    g->phase=RG_LISTEN;g->close_at=now+RG_WINDOW_MS;g->next_advert=0;g->save_error=false;note(g,PD_WINDOW,PD_OPEN);return true;
}
bool rg_choose(rg_t*g,unsigned i,uint64_t now){if(g->phase!=RG_LISTEN||g->record.role||i>=g->found_count||now>=g->close_at)return false;
    g->selected=g->found[i];g->phase=RG_WAIT_KEY;g->next_advert=0;return true;
}
static rg_frame frame(unsigned t,const uint8_t *gid,const uint8_t *dest){rg_frame f={.magic={'R','G',1},.type=t};memcpy(f.gid,gid,8);memcpy(f.dest,dest,6);return f;}
static bool sign(const rg_member*m,const rg_frame*f,uint8_t tag[32]){return rg_mac(m->key,32,f,offsetof(rg_frame,tag),tag);}
static bool transmit(rg_t*g,const rg_member*m,rg_frame*f){uint8_t tag[32];if(!sign(m,f,tag)){frame_note(g,f,PD_SIGN_FAILED);return false;}memcpy(f->tag,tag,16);return g->io.send(g->io.ctx,m->mac,f);}
static bool verified(const rg_member*m,const rg_frame*f){uint8_t tag[32];return sign(m,f,tag)&&same(f->tag,tag,16);}
static void proof(rg_t*g,unsigned t,const rg_member*m,const uint8_t *gid){rg_frame f=frame(t,gid,m->mac);transmit(g,m,&f);}
/* Bind both roles, both public keys, both addresses and the selected group.
 * The discovery commitment fixes the origin key before the follower reveals its own. */
static bool derive(rg_t*g,const uint8_t *other,const uint8_t *pub,const uint8_t *gid){
    bool origin=g->record.role==RG_ORIGIN;uint8_t shared[32],sas[32],lmk[32];
    struct {uint8_t domain[5],gid[8],origin[6],follower[6],op[65],fp[65];} context={.domain={'R','G','K',1,0}};
    memcpy(context.gid,gid,8);memcpy(context.origin,origin?g->mac:other,6);memcpy(context.follower,origin?other:g->mac,6);
    memcpy(context.op,origin?g->pub:pub,65);memcpy(context.fp,origin?pub:g->pub,65);
    rg_member m;memcpy(m.mac,other,6);
    bool ok=rg_agree(g->eph,pub,shared)&&rg_mac(shared,32,&context,sizeof(context),m.key)&&
        rg_mac(m.key,32,"compare",7,sas)&&rg_mac(m.key,32,"LMK",3,lmk)&&g->io.peer(g->io.ctx,other,lmk);
    if(ok){g->candidate=m;g->sas=number(sas);g->phase=RG_COMPARE;g->next_advert=0;}
    wipe(shared,sizeof(shared));wipe(lmk,sizeof(lmk));wipe(&m,sizeof(m));return ok;
}
static void accept_origin(rg_t*g){
    rg_record r=g->record;if(!g->confirmed||!g->remote_confirmed||r.count>=RG_MAX)return;
    r.member[r.count++]=g->candidate;
    bool ok=save(g,&r);note(g,PD_ORIGIN_SAVE,ok?PD_OK:PD_FAILED);
    if(ok)proof(g,RG_MEMBER,&g->candidate,r.gid);
    rg_close(g);
}
void rg_confirm(rg_t*g,uint64_t now){if(g->phase!=RG_COMPARE||now>=g->close_at)return;g->confirmed=true;
    note(g,PD_MATCH,PD_LOCAL);
    if(g->record.role==RG_ORIGIN)accept_origin(g);else proof(g,RG_CONFIRM,&g->candidate,g->selected.gid);
}
static void pairing(rg_t*g,const uint8_t *src,const rg_frame*f){
    if(f->type==RG_OFFER && g->phase==RG_LISTEN && !g->record.role && same(f->dest,broadcast,6) && !zero(f->gid,8)){
        unsigned i=0;while(i<g->found_count&&!same(g->found[i].mac,src,6))i++;
        if(i==RG_DISCOVER_MAX)return;
        if(i==g->found_count)g->found_count++;
        memcpy(g->found[i].mac,src,6);memcpy(g->found[i].gid,f->gid,8);memcpy(g->found[i].commit,f->body,32);return;
    }
    if(!same(f->dest,g->mac,6)){frame_note(g,f,PD_DEST);return;}
    if(f->type==RG_JOIN && g->phase==RG_LISTEN && g->record.role==RG_ORIGIN && same(f->gid,g->record.gid,8) && member(g,src)<0){
        if(derive(g,src,f->body,f->gid)){rg_frame reveal=frame(RG_REVEAL,f->gid,src);memcpy(reveal.body,g->pub,65);g->io.send(g->io.ctx,broadcast,&reveal);}return;
    }
    if(f->type==RG_REVEAL && g->phase==RG_WAIT_KEY && same(src,g->selected.mac,6)&&same(f->gid,g->selected.gid,8)){
        uint8_t hash[32];if(rg_hash(f->body,65,hash)&&same(hash,g->selected.commit,32))derive(g,src,f->body,f->gid);return;
    }
    if(g->phase!=RG_COMPARE){frame_note(g,f,PD_PHASE);return;}
    if(!same(src,g->candidate.mac,6)){frame_note(g,f,PD_SOURCE);return;}
    if(!verified(&g->candidate,f)){frame_note(g,f,PD_AUTH);return;}
    if(g->record.role==RG_ORIGIN && f->type==RG_CONFIRM){
        if(!same(f->gid,g->record.gid,8)){frame_note(g,f,PD_GROUP);return;}
        g->remote_confirmed=true;frame_note(g,f,PD_VALID);accept_origin(g);
    }else if(!g->record.role && f->type==RG_MEMBER){
        if(!g->confirmed){frame_note(g,f,PD_NOT_CONFIRMED);return;}
        if(!same(f->gid,g->selected.gid,8)){frame_note(g,f,PD_GROUP);return;}
        frame_note(g,f,PD_VALID);
        rg_record r={.role=RG_FOLLOWER,.count=1};memcpy(r.gid,f->gid,8);r.member[0]=g->candidate;
        bool ok=save(g,&r);note(g,PD_FOLLOWER_SAVE,ok?PD_OK:PD_FAILED);rg_close(g);
    }else{
        frame_note(g,f,PD_ROLE);
    }
}
/* A single local meter backs every issued grant. Revoke together, retaining
 * each peer's previous ACK independently from a subsequently revoked grant. */
static void revoke_grants(rg_t*g,uint64_t now){
    for(unsigned i=0;i<g->record.count;i++){
        rg_live*l=&g->live[i];
        if(now<l->grant_until)memcpy(l->revoked,l->grant,16);
        l->grant_until=0;
    }
}
static void fanout_except(rg_t*g,uint64_t now,unsigned skip);
static void reply_status(rg_t*g,unsigned i,const rg_frame*f,uint64_t now){
    const rg_member*m=&g->record.member[i];rg_live*l=&g->live[i];
    rg_frame reply=frame(RG_STATUS,g->record.gid,m->mac);memcpy(reply.token,f->token,16);
    bool ready=g->io.ready(g->io.ctx);
    if(!ready)revoke_grants(g,now);
    if(ready && now>=l->grant_until){
        ready=rg_random(l->grant,16)&&!zero(l->grant,16);l->grant_until=ready?now+RG_TICKET_MS:0;
    }
    if(ready)memcpy(reply.body,l->grant,16);
    reply.value=ready?RG_READY:RG_BUSY;transmit(g,m,&reply);
}
static void handle_start(rg_t*g,unsigned i,const rg_frame*f,uint64_t now){
    const rg_member*m=&g->record.member[i];rg_live*l=&g->live[i];uint8_t result;
    if(zero(f->token,16))return;
    if(same(f->token,l->used,16))result=l->last_result;
    else if(same(f->token,l->revoked,16))result=RG_BUSY;
    else {
        if(now>=l->grant_until||!same(f->token,l->grant,16))return;
        l->grant_until=0;revoke_grants(g,now);
        memcpy(l->used,f->token,16);
        result=l->last_result=(g->io.ready(g->io.ctx) && g->io.start(g->io.ctx))?RG_STARTED:RG_BUSY;
        if(result==RG_STARTED && g->record.role==RG_ORIGIN)fanout_except(g,now,i);
    }
    rg_frame reply=frame(RG_ACK,g->record.gid,m->mac);memcpy(reply.token,f->token,16);reply.value=result;transmit(g,m,&reply);
}
void rg_receive(rg_t*g,const uint8_t src[6],const rg_frame*f,size_t n,uint64_t now){
    if(n!=sizeof(*f)||memcmp(f->magic,"RG\1",3))return;
    if(!unicast(src)||same(src,g->mac,6)){frame_note(g,f,PD_SOURCE);return;}
    if(g->phase && now>=g->close_at){note(g,PD_WINDOW,PD_TIMEOUT);rg_close(g);}
    int i=member(g,src);
    /* A committed peer can be retrying its final confirmation while the
     * origin is enrolling someone else. Verify with its stored key below. */
    if(g->phase && f->type<=RG_MEMBER && i<0){pairing(g,src,f);return;}
    if(i<0){frame_note(g,f,PD_PHASE);return;}
    if(!same(f->dest,g->mac,6)){frame_note(g,f,PD_DEST);return;}
    if(!same(f->gid,g->record.gid,8)){frame_note(g,f,PD_GROUP);return;}
    const rg_member*m=&g->record.member[i];if(!verified(m,f)){frame_note(g,f,PD_AUTH);return;}
    rg_live*l=&g->live[i];
    if(g->record.role==RG_ORIGIN && f->type==RG_CONFIRM){frame_note(g,f,PD_STORED_VALID);proof(g,RG_MEMBER,m,g->record.gid);return;}
    if(f->type==RG_STATUS && now<l->next_poll && !zero(l->poll,16) && same(f->token,l->poll,16) && (f->value==RG_BUSY || (f->value==RG_READY&&!zero(f->body,16)&&!same(f->body,l->sent,16)))){
        memset(l->poll,0,16);l->status=f->value;l->valid_until=now+RG_POLL_MS*2;memcpy(l->ticket,f->body,16);
    }else if(f->type==RG_ACK && l->result==RG_PENDING && now<l->ack_until && same(l->sent,f->token,16) && (f->value==RG_STARTED||f->value==RG_BUSY))l->result=f->value;
    else if(f->type==RG_POLL)reply_status(g,i,f,now);
    else if(f->type==RG_START)handle_start(g,i,f,now);
}
void rg_tick(rg_t*g,uint64_t now){
    /* Do not let a previously issued grant survive an observed loss of
     * readiness, even if readiness returns before the next radio poll. */
    for(unsigned i=0;i<g->record.count;i++){
        if(now<g->live[i].grant_until){
            if(!g->io.ready || !g->io.ready(g->io.ctx))revoke_grants(g,now);
            break; /* one local meter; no readiness read when no grant is live */
        }
    }
    if(g->phase && now>=g->close_at){note(g,PD_WINDOW,PD_TIMEOUT);rg_close(g);}
    if(g->phase && now>=g->next_advert){g->next_advert=now+300;
        if(g->record.role==RG_ORIGIN){bool reveal=g->phase==RG_COMPARE;rg_frame f=frame(reveal?RG_REVEAL:RG_OFFER,g->record.gid,reveal?g->candidate.mac:broadcast);
            if(reveal)memcpy(f.body,g->pub,65);else if(!rg_hash(g->pub,65,f.body))return;
            g->io.send(g->io.ctx,broadcast,&f);
        }else if(g->phase==RG_WAIT_KEY){rg_frame f=frame(RG_JOIN,g->selected.gid,g->selected.mac);memcpy(f.body,g->pub,65);g->io.send(g->io.ctx,broadcast,&f);}
        else if(g->phase==RG_COMPARE && g->confirmed)proof(g,RG_CONFIRM,&g->candidate,g->selected.gid);
    }

    for(unsigned i=0;i<g->record.count;i++){rg_live*l=&g->live[i];const rg_member*m=&g->record.member[i];
        if(now>=l->valid_until)l->status=RG_UNAVAILABLE;
        if(l->result==RG_PENDING && now>=l->ack_until)l->result=RG_NO_ACK;
        if(now<l->next_poll)continue;
        l->next_poll=now+RG_POLL_MS;if(!rg_random(l->poll,16)){memset(l->poll,0,16);continue;}
        rg_frame f=frame(RG_POLL,g->record.gid,m->mac);memcpy(f.token,l->poll,16);transmit(g,m,&f);
    }
}
static void fanout_except(rg_t*g,uint64_t now,unsigned skip){if(g->phase)return;
    for(unsigned i=0;i<g->record.count;i++){rg_live*l=&g->live[i];const rg_member*m=&g->record.member[i];
        if(i==skip)continue;
        if(now>=l->valid_until || l->status!=RG_READY){l->result=(now<l->valid_until && l->status==RG_BUSY)?RG_BUSY:RG_UNAVAILABLE;continue;}
        rg_frame f=frame(RG_START,g->record.gid,m->mac);memcpy(f.token,l->ticket,16);memcpy(l->sent,f.token,16);
        l->valid_until=0;l->result=transmit(g,m,&f)?RG_PENDING:RG_UNAVAILABLE;l->ack_until=now+RG_TICKET_MS;
    }
}
void rg_fanout(rg_t*g,uint64_t now){
    revoke_grants(g,now); /* Caller has already admitted this physical press. */
    fanout_except(g,now,RG_MAX);
}
