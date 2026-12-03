/* Host-only provider. Exercises real P-256 / HMAC interoperability between
 * independently generated keys. Firmware links rg_psa.c, never this file. */
#include "rg.h"
#include <openssl/ec.h>
#include <openssl/obj_mac.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
static EC_KEY *keys[8];
bool rg_random(uint8_t*p,size_t n){return RAND_bytes(p,(int)n)==1;}
bool rg_hash(const void*p,size_t n,uint8_t out[32]){return SHA256(p,n,out)!=NULL;}
bool rg_mac(const uint8_t*k,size_t z,const void*p,size_t n,uint8_t out[32]){unsigned l;return HMAC(EVP_sha256(),k,(int)z,p,n,out,&l)!=NULL && l==32;}
bool rg_ephemeral(uint32_t*id,uint8_t pub[65]){for(unsigned i=1;i<8;i++)if(!keys[i]){EC_KEY*k=EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);if(k && EC_KEY_generate_key(k)==1 && i2o_ECPublicKey(k,&pub)==65){*id=i;keys[i]=k;return true;}EC_KEY_free(k);return false;}return false;}
void rg_destroy(uint32_t id){EC_KEY_free(keys[id]);keys[id]=NULL;}
bool rg_agree(uint32_t id,const uint8_t pub[65],uint8_t out[32]){EC_KEY*k=keys[id];const EC_GROUP*g=EC_KEY_get0_group(k);EC_POINT*q=EC_POINT_new(g);if(!q)return false;bool ok=EC_POINT_oct2point(g,q,pub,65,NULL)==1 && EC_POINT_is_on_curve(g,q,NULL)==1 && ECDH_compute_key(out,32,q,k,NULL)==32;EC_POINT_free(q);return ok;}
