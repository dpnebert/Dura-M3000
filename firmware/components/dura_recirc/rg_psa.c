#include "rg.h"
#include "psa/crypto.h"

bool rg_random(uint8_t *p,size_t n){return psa_crypto_init()==PSA_SUCCESS && psa_generate_random(p,n)==PSA_SUCCESS;}
bool rg_hash(const void*p,size_t n,uint8_t out[32]){size_t len=0;return psa_hash_compute(PSA_ALG_SHA_256,p,n,out,32,&len)==PSA_SUCCESS && len==32;}
bool rg_mac(const uint8_t *key,size_t k,const void*p,size_t n,uint8_t out[32]){
    psa_key_attributes_t a=PSA_KEY_ATTRIBUTES_INIT;psa_key_id_t id=0;size_t len=0;
    psa_set_key_type(&a,PSA_KEY_TYPE_HMAC);psa_set_key_algorithm(&a,PSA_ALG_HMAC(PSA_ALG_SHA_256));psa_set_key_usage_flags(&a,PSA_KEY_USAGE_SIGN_MESSAGE);
    if(psa_import_key(&a,key,k,&id)!=PSA_SUCCESS)return false;
    bool ok=psa_mac_compute(id,PSA_ALG_HMAC(PSA_ALG_SHA_256),p,n,out,32,&len)==PSA_SUCCESS && len==32;
    psa_destroy_key(id);return ok;
}
bool rg_ephemeral(uint32_t *handle,uint8_t pub[65]){
    psa_key_attributes_t a=PSA_KEY_ATTRIBUTES_INIT;psa_key_id_t id=0;size_t len=0;
    psa_set_key_type(&a,PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));psa_set_key_bits(&a,256);
    psa_set_key_algorithm(&a,PSA_ALG_ECDH);psa_set_key_usage_flags(&a,PSA_KEY_USAGE_DERIVE);
    if(psa_crypto_init()!=PSA_SUCCESS || psa_generate_key(&a,&id)!=PSA_SUCCESS)return false;
    if(psa_export_public_key(id,pub,65,&len)!=PSA_SUCCESS || len!=65){psa_destroy_key(id);return false;}
    *handle=id;return true;
}
void rg_destroy(uint32_t id){psa_destroy_key(id);}
bool rg_agree(uint32_t id,const uint8_t pub[65],uint8_t shared[32]){size_t len=0;return psa_raw_key_agreement(PSA_ALG_ECDH,id,pub,65,shared,32,&len)==PSA_SUCCESS && len==32;}
