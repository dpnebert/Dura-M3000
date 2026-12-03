/* Two controllers, deterministic clock, lossy queued radio. No hardware calls. */
#include "rg.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct { rg_t g; rg_record disk; bool fail, idle; int starts; } node;
static node a,b,c;
static struct msg { uint8_t from[6],to[6]; rg_frame f; } wire[512], last_start;
static unsigned rd,wr; static uint64_t now=100;
static bool store(void *ctx,const rg_record *r){node*n=ctx;if(n->fail)return false;n->disk=*r;return true;}
static bool send(void *ctx,const uint8_t *to,const rg_frame*f){node*n=ctx;assert(wr<512);struct msg*m=&wire[wr++];memcpy(m->from,n->g.mac,6);memcpy(m->to,to,6);m->f=*f;if(f->type==RG_START)last_start=*m;return true;}
static bool ready(void *ctx){return ((node*)ctx)->idle;}
static bool start(void *ctx){node*n=ctx;if(!n->idle)return false;n->idle=false;n->starts++;return true;}
static bool peer(void *ctx,const uint8_t*m,const uint8_t*k){(void)ctx;(void)m;(void)k;return true;}
static void boot(node*n,int id){rg_ops ops={.ctx=n,.store=store,.send=send,.peer=peer,.ready=ready,.start=start};uint8_t mac[6]={2,0,0,0,0,id};rg_init(&n->g,&ops,mac,&n->disk);n->idle=true;}
static void deliver(node*n,const struct msg*m){if(!memcmp(n->g.mac,m->from,6))return;if(m->to[0]==255||!memcmp(n->g.mac,m->to,6))rg_receive(&n->g,m->from,&m->f,sizeof(m->f),now);}
static void flush(void){while(rd<wr){struct msg m=wire[rd++];deliver(&a,&m);deliver(&b,&m);deliver(&c,&m);}}
static void tick(void){now+=300;rg_tick(&a.g,now);rg_tick(&b.g,now);rg_tick(&c.g,now);flush();}
int main(void){boot(&a,1);boot(&b,2);boot(&c,3);
 assert(rg_create(&a.g));assert(rg_open(&a.g,now));assert(rg_open(&b.g,now));tick();assert(b.g.found_count==1);assert(rg_choose(&b.g,0,now));tick();assert(a.g.phase==RG_COMPARE && b.g.phase==RG_COMPARE);assert(a.g.sas==b.g.sas);assert(!a.disk.count&&!b.disk.count);rg_confirm(&a.g,now);tick();assert(!a.disk.count);rg_confirm(&b.g,now);tick();assert(a.disk.count==1 && b.disk.count==1);assert(b.disk.role==RG_FOLLOWER);assert(!c.disk.role);assert(!a.starts&&!b.starts);
 boot(&a,1);boot(&b,2);tick();assert(a.g.live[0].status==RG_READY);rg_fanout(&a.g,now);flush();assert(b.starts==1 && a.g.live[0].result==RG_STARTED);b.idle=true;deliver(&b,&last_start);assert(b.starts==1);
 boot(&b,2);deliver(&b,&last_start);assert(b.starts==1);
 /* A reboot discards the follower's ticket. Poll at the actual due time;
  * a 300 ms pairing tick is shorter than the 400 ms polling interval. */
 now=a.g.live[0].next_poll;rg_tick(&a.g,now);flush();assert(a.g.live[0].status==RG_READY);
 b.idle=false;unsigned before=wr;rg_fanout(&a.g,now);assert(wr==before+1 && wire[before].f.type==RG_START);
 flush();assert(b.starts==1 && a.g.live[0].result==RG_BUSY);
 b.idle=true;now=a.g.live[0].next_poll;rg_tick(&a.g,now);flush();before=wr;rg_fanout(&a.g,now);
 assert(wr==before+1 && wire[before].f.type==RG_START);struct msg delayed=wire[before];rd=wr;
 now+=RG_TICKET_MS;deliver(&b,&delayed);assert(b.starts==1);rg_tick(&a.g,now);assert(a.g.live[0].result==RG_NO_ACK);
 rg_fanout(&a.g,now);assert(a.g.live[0].result==RG_UNAVAILABLE);tick();assert(b.starts==1);
 a.fail=true;assert(!rg_remove(&a.g,0));assert(a.g.record.count==1);a.fail=false;assert(rg_remove(&a.g,0));assert(!a.g.record.count);rg_fanout(&a.g,now);flush();assert(b.starts==1);assert(rg_clear(&b.g));boot(&b,2);assert(!b.g.record.role);b.disk=a.disk;b.disk.count=255;boot(&b,2);assert(!b.g.record.role);puts("PASS: confirmed enrollment, reboot, ready/start/ACK, duplicate, replay, busy, offline, removal and corrupt record");}
