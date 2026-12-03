#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "rg_pair_diag.h"

/* Private RECIRC protocol, not the V2 peer/coordinator protocol. All wire and
 * persistent fields are octets, never native integers or pointers. */
#define RG_MAX 3
#define RG_WINDOW_MS 60000
#define RG_TICKET_MS 1500
#define RG_POLL_MS 400
#define RG_DISCOVER_MAX 4

enum { RG_NONE, RG_ORIGIN, RG_FOLLOWER };
enum { RG_CLOSED, RG_LISTEN, RG_WAIT_KEY, RG_COMPARE };
enum { RG_OFFER=1, RG_JOIN, RG_REVEAL, RG_CONFIRM, RG_MEMBER, RG_POLL, RG_STATUS, RG_START, RG_ACK };
enum { RG_UNKNOWN, RG_READY, RG_BUSY, RG_STARTED, RG_UNAVAILABLE, RG_PENDING, RG_NO_ACK };
typedef struct { uint8_t mac[6], key[32]; } rg_member;
typedef struct { uint8_t version,role,count,self[6],gid[8]; rg_member member[RG_MAX]; uint8_t crc[4]; } rg_record;
typedef struct { uint8_t magic[3],type,gid[8],dest[6],token[16],value,body[65],tag[16]; } rg_frame;
typedef struct {
    void *ctx;
    bool (*store)(void*,const rg_record*);
    bool (*send)(void*,const uint8_t*,const rg_frame*);
    /* NULL removes; otherwise 32 pair-derived bytes: LMK[16] || PMK[16]. */
    bool (*peer)(void*,const uint8_t*,const uint8_t*);
    bool (*ready)(void*);
    bool (*start)(void*);
    void (*pair_diag)(void*,rg_pair_stage,rg_pair_result); /* optional; board task only */
} rg_ops;
typedef struct { uint8_t mac[6],gid[8],commit[32]; } rg_offer;
typedef struct {
    uint8_t poll[16],ticket[16],sent[16],status,result;
    uint64_t next_poll,valid_until,ack_until;
    /* Incoming authority issued to this member (independent of its outbound ticket). */
    uint8_t grant[16],used[16],revoked[16],last_result;
    uint64_t grant_until;
} rg_live;
typedef struct {
    rg_ops io; uint8_t mac[6]; rg_record record; rg_live live[RG_MAX];
    unsigned phase,found_count,sas; bool confirmed,remote_confirmed,save_error;
    uint64_t close_at,next_advert; uint32_t eph; uint8_t pub[65];
    rg_offer found[RG_DISCOVER_MAX],selected; rg_member candidate;

} rg_t;
void rg_init(rg_t*,const rg_ops*,const uint8_t mac[6],const rg_record*);
bool rg_valid(const rg_record*,const uint8_t mac[6]);
bool rg_create(rg_t*); bool rg_remove(rg_t*,unsigned); bool rg_clear(rg_t*);
bool rg_open(rg_t*,uint64_t); bool rg_choose(rg_t*,unsigned,uint64_t);
void rg_confirm(rg_t*,uint64_t); void rg_close(rg_t*);
void rg_receive(rg_t*,const uint8_t from[6],const rg_frame*,size_t,uint64_t);
void rg_tick(rg_t*,uint64_t); void rg_fanout(rg_t*,uint64_t);
unsigned rg_code(const uint8_t gid[8]);
/* Cryptographic primitives (IDF PSA; no firmware fallback). */
bool rg_random(uint8_t*,size_t); bool rg_hash(const void*,size_t,uint8_t[32]);
bool rg_mac(const uint8_t*,size_t,const void*,size_t,uint8_t[32]);
bool rg_ephemeral(uint32_t*,uint8_t[65]); void rg_destroy(uint32_t);
bool rg_agree(uint32_t,const uint8_t[65],uint8_t[32]);
