#include "stratus_auth.h"
#include "mbedtls/asn1.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/pk.h"
#include <string.h>

static mbedtls_x509_crt certificate;
static bool certificate_ready;

void stratus_auth_reset(void){
    mbedtls_x509_crt_free(&certificate);
    mbedtls_x509_crt_init(&certificate);
    certificate_ready=false;
}

static bool parameter(const uint8_t *data,size_t len,const uint8_t **value,size_t *size){
    if(len<4||((size_t)data[0]<<8|data[1])!=len||data[2]||data[3])return false;
    *value=data+4;*size=len-4;
    return true;
}

static bool der(unsigned char **p,const unsigned char *end,int tag,size_t *len){
    return mbedtls_asn1_get_tag(p,end,len,tag)==0;
}

bool stratus_auth_certificate(const uint8_t *data,size_t len){
    stratus_auth_reset();
    const uint8_t *value;size_t size,n;
    if(!parameter(data,len,&value,&size))return false;
    unsigned char *p=(unsigned char *)value;
    const unsigned char *end=value+size;
    const int sequence=MBEDTLS_ASN1_CONSTRUCTED|MBEDTLS_ASN1_SEQUENCE;
    const int explicit_zero=MBEDTLS_ASN1_CONTEXT_SPECIFIC|MBEDTLS_ASN1_CONSTRUCTED;
    static const unsigned char signed_data_oid[]={0x2a,0x86,0x48,0x86,0xf7,0x0d,1,7,2};
    if(!der(&p,end,sequence,&n)||p+n!=end||
       !der(&p,end,MBEDTLS_ASN1_OID,&n)||n!=sizeof(signed_data_oid)||memcmp(p,signed_data_oid,n))return false;
    p+=n;
    if(!der(&p,end,explicit_zero,&n)||p+n!=end||
       !der(&p,end,sequence,&n)||p+n!=end)return false;
    if(!der(&p,end,MBEDTLS_ASN1_INTEGER,&n))return false;
    p+=n;
    if(!der(&p,end,MBEDTLS_ASN1_CONSTRUCTED|MBEDTLS_ASN1_SET,&n))return false;
    p+=n;
    if(!der(&p,end,sequence,&n))return false;
    p+=n;
    if(!der(&p,end,explicit_zero,&n))return false;
    const unsigned char *cert_end=p+n;
    const unsigned char *cert_start=p;
    if(!der(&p,cert_end,sequence,&n)||p+n!=cert_end)return false;
    if(mbedtls_x509_crt_parse_der(&certificate,cert_start,(size_t)(cert_end-cert_start))!=0||
       !mbedtls_pk_can_do(&certificate.pk,MBEDTLS_PK_RSA)||
       mbedtls_pk_get_bitlen(&certificate.pk)<1024){
        stratus_auth_reset();return false;
    }
    // Legacy accessories can have expired leaf certificates. This verifies
    // proof of possession of the supplied key, without asserting CA trust.
    certificate_ready=true;
    return true;
}

bool stratus_auth_verify(const uint8_t challenge[20],const uint8_t *data,size_t len){
    const uint8_t *signature;size_t size;
    if(!certificate_ready||!parameter(data,len,&signature,&size)||
       size!=mbedtls_pk_get_len(&certificate.pk))return false;
    return mbedtls_pk_verify(&certificate.pk,MBEDTLS_MD_SHA1,challenge,20,signature,size)==0;
}
