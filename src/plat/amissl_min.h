/*
 * Moonlight-Amiga
 * Copyright (C) 2026 Anubis (Enrique Ferrari Lorenzo)
 *
 * Este programa es software libre: puedes redistribuirlo y/o modificarlo
 * segun los terminos de la Licencia Publica General de GNU, version 3
 * (GNU GPL v3), publicada por la Free Software Foundation.
 * Se distribuye SIN NINGUNA GARANTIA, ni siquiera la de COMERCIALIZACION o
 * IDONEIDAD PARA UN FIN CONCRETO. Ver el fichero COPYING.
 */
/*
 * amissl_min.h - declaraciones minimas de AmiSSL para vbcc (paso H1).
 *
 * POR QUE EXISTE: proto/amissl.h del SDK incluye inline/amissl_protos.h, que
 * declara miles de funciones, y vbcc no digiere al menos una
 * (OPENSSL_sk_set_cmp_thunks, linea 16002: devuelve un puntero a funcion con
 * __reg; errores 35/36/37 en build.log de la 0.1.37). Como solo usamos
 * EVP (AES), RAND_bytes y la apertura de la biblioteca, se declaran aqui esas
 * pocas funciones con EXACTAMENTE la misma sintaxis y los mismos
 * desplazamientos (LVO) que el SDK 6.1. No se incluyen las cabeceras de OpenSSL.
 *
 * Si se actualiza AmiSSL, comprobar los LVO contra
 * Developer/include/inline/amissl_protos.h y Developer/fd/amissl_lib.fd.
 *
 * SIN PROBAR en el Amiga.
 */
#ifndef AMISSL_MIN_H
#define AMISSL_MIN_H

#include <exec/types.h>
#include <exec/libraries.h>
#include <utility/tagitem.h>

/* Tipos opacos. EVP_CIPHER_CTX lo declara PlatformCrypto.h del nucleo (mismo typedef). */
#include "PlatformCrypto.h"
typedef struct evp_cipher_st EVP_CIPHER;
typedef struct engine_st ENGINE;

/* --- del SDK: libraries/amisslmaster.h y amissl/tags.h (valores copiados) --- */
#include <libraries/amisslmaster.h>   /* AMISSL_CURRENT_VERSION, AMISSLMASTER_MIN_VERSION */
#include <amissl/tags.h>              /* AmiSSL_ErrNoPtr, AmiSSL_GetAmiSSLBase, ... */

/* --- constantes de OpenSSL (evp.h) --- */
#define EVP_CTRL_GCM_SET_IVLEN 0x9    /* = EVP_CTRL_AEAD_SET_IVLEN */
#define EVP_CTRL_GCM_GET_TAG   0x10   /* = EVP_CTRL_AEAD_GET_TAG   */
#define EVP_CTRL_GCM_SET_TAG   0x11   /* = EVP_CTRL_AEAD_SET_TAG   */

extern struct Library *AmiSSLMasterBase;
extern struct Library *AmiSSLBase;
extern struct Library *AmiSSLExtBase;

/* --- amisslmaster.library --- */
LONG __OpenAmiSSLTagList(__reg("a6") struct Library * , __reg("d0") LONG APIVersion , __reg("a0") struct TagItem * tagList ) = "\tjsr\t-60(a6)";
#define OpenAmiSSLTagList(APIVersion, tagList) __OpenAmiSSLTagList(AmiSSLMasterBase, (APIVersion), (tagList))
void __CloseAmiSSL(__reg("a6") struct Library * ) = "\tjsr\t-42(a6)";
#define CloseAmiSSL() __CloseAmiSSL(AmiSSLMasterBase)

/* --- amissl.library --- */
long __InitAmiSSLA(__reg("a6") struct Library * , __reg("a0") struct TagItem * tagList ) = "\tjsr\t-36(a6)";
#define InitAmiSSLA(tagList) __InitAmiSSLA(AmiSSLBase, (tagList))
long __CleanupAmiSSLA(__reg("a6") struct Library * , __reg("a0") struct TagItem * tagList ) = "\tjsr\t-42(a6)";
#define CleanupAmiSSLA(tagList) __CleanupAmiSSLA(AmiSSLBase, (tagList))

EVP_CIPHER_CTX * __EVP_CIPHER_CTX_new(__reg("a6") struct Library * ) = "\tjsr\t-13200(a6)";
#define EVP_CIPHER_CTX_new() __EVP_CIPHER_CTX_new(AmiSSLBase)
void __EVP_CIPHER_CTX_free(__reg("a6") struct Library * , __reg("a0") EVP_CIPHER_CTX * a ) = "\tjsr\t-13206(a6)";
#define EVP_CIPHER_CTX_free(a) __EVP_CIPHER_CTX_free(AmiSSLBase, (a))
int __EVP_CIPHER_CTX_ctrl(__reg("a6") struct Library * , __reg("a0") EVP_CIPHER_CTX * ctx , __reg("d0") int type , __reg("d1") int arg , __reg("a1") void * ptr ) = "\tjsr\t-3072(a6)";
#define EVP_CIPHER_CTX_ctrl(ctx, type, arg, ptr) __EVP_CIPHER_CTX_ctrl(AmiSSLBase, (ctx), (type), (arg), (ptr))
int __EVP_EncryptInit_ex(__reg("a6") struct Library * , __reg("a0") EVP_CIPHER_CTX * ctx , __reg("a1") const EVP_CIPHER * cipher , __reg("a2") ENGINE * impl , __reg("a3") const unsigned char * key , __reg("d0") const unsigned char * iv ) = "\tjsr\t-2892(a6)";
#define EVP_EncryptInit_ex(ctx, cipher, impl, key, iv) __EVP_EncryptInit_ex(AmiSSLBase, (ctx), (cipher), (impl), (key), (iv))
int __EVP_EncryptUpdate(__reg("a6") struct Library * , __reg("a0") EVP_CIPHER_CTX * ctx , __reg("a1") unsigned char * out , __reg("a2") int * outl , __reg("a3") const unsigned char * in , __reg("d0") int inl ) = "\tjsr\t-2898(a6)";
#define EVP_EncryptUpdate(ctx, out, outl, in, inl) __EVP_EncryptUpdate(AmiSSLBase, (ctx), (out), (outl), (in), (inl))
int __EVP_EncryptFinal_ex(__reg("a6") struct Library * , __reg("a0") EVP_CIPHER_CTX * ctx , __reg("a1") unsigned char * out , __reg("a2") int * outl ) = "\tjsr\t-2904(a6)";
#define EVP_EncryptFinal_ex(ctx, out, outl) __EVP_EncryptFinal_ex(AmiSSLBase, (ctx), (out), (outl))
int __EVP_DecryptInit_ex(__reg("a6") struct Library * , __reg("a0") EVP_CIPHER_CTX * ctx , __reg("a1") const EVP_CIPHER * cipher , __reg("a2") ENGINE * impl , __reg("a3") const unsigned char * key , __reg("d0") const unsigned char * iv ) = "\tjsr\t-2922(a6)";
#define EVP_DecryptInit_ex(ctx, cipher, impl, key, iv) __EVP_DecryptInit_ex(AmiSSLBase, (ctx), (cipher), (impl), (key), (iv))
int __EVP_DecryptUpdate(__reg("a6") struct Library * , __reg("a0") EVP_CIPHER_CTX * ctx , __reg("a1") unsigned char * out , __reg("a2") int * outl , __reg("a3") const unsigned char * in , __reg("d0") int inl ) = "\tjsr\t-2928(a6)";
#define EVP_DecryptUpdate(ctx, out, outl, in, inl) __EVP_DecryptUpdate(AmiSSLBase, (ctx), (out), (outl), (in), (inl))
int __EVP_DecryptFinal_ex(__reg("a6") struct Library * , __reg("a0") EVP_CIPHER_CTX * ctx , __reg("a1") unsigned char * outm , __reg("a2") int * outl ) = "\tjsr\t-2940(a6)";
#define EVP_DecryptFinal_ex(ctx, outm, outl) __EVP_DecryptFinal_ex(AmiSSLBase, (ctx), (outm), (outl))
const EVP_CIPHER * __EVP_aes_128_gcm(__reg("a6") struct Library * ) = "\tjsr\t-12468(a6)";
#define EVP_aes_128_gcm() __EVP_aes_128_gcm(AmiSSLBase)
const EVP_CIPHER * __EVP_aes_128_cbc(__reg("a6") struct Library * ) = "\tjsr\t-3384(a6)";
#define EVP_aes_128_cbc() __EVP_aes_128_cbc(AmiSSLBase)
int __RAND_bytes(__reg("a6") struct Library * , __reg("a0") unsigned char * buf , __reg("d0") int num ) = "\tjsr\t-5952(a6)";
#define RAND_bytes(buf, num) __RAND_bytes(AmiSSLBase, (buf), (num))


/* ===== Paso I1: certificado de cliente, firma, SHA y AES-ECB =====
 *
 * Generado a partir de Developer/fd/amissl_lib.fd del SDK 6.1 (bias + 6 por funcion;
 * se comprobo contra los LVO de H1: EVP_CIPHER_CTX_new -13200, RAND_bytes -5952).
 * Tipos opacos: con AmiSSL_UsesOpenSSLStructs=FALSE nunca se mira dentro de ellos.
 */
#include <stddef.h>
typedef struct evp_pkey_st       EVP_PKEY;
typedef struct evp_pkey_ctx_st   EVP_PKEY_CTX;
typedef struct evp_md_st         EVP_MD;
typedef struct evp_md_ctx_st     EVP_MD_CTX;
typedef struct x509_st           X509;
typedef struct X509_name_st      X509_NAME;
typedef struct X509_algor_st     X509_ALGOR;
typedef struct bio_st            BIO;
typedef struct bio_method_st     BIO_METHOD;
typedef struct asn1_string_st    ASN1_STRING;
typedef struct asn1_string_st    ASN1_TIME;
typedef struct asn1_string_st    ASN1_INTEGER;
typedef struct asn1_string_st    ASN1_BIT_STRING;

#define ML_EVP_PKEY_RSA  6        /* NID_rsaEncryption = EVP_PKEY_RSA (obj_mac.h) */
#define ML_MBSTRING_ASC  0x1001   /* MBSTRING_FLAG | 1 (asn1.h) */

const EVP_CIPHER * __EVP_aes_128_ecb(__reg("a6") struct Library * ) = "\tjsr\t-3378(a6)";
#define EVP_aes_128_ecb() __EVP_aes_128_ecb(AmiSSLBase)
int __EVP_CIPHER_CTX_set_padding(__reg("a6") struct Library * , __reg("a0") EVP_CIPHER_CTX * c , __reg("d0") int pad ) = "\tjsr\t-3066(a6)";
#define EVP_CIPHER_CTX_set_padding(c, pad) __EVP_CIPHER_CTX_set_padding(AmiSSLBase, (c), (pad))
const EVP_MD * __EVP_sha1(__reg("a6") struct Library * ) = "\tjsr\t-3120(a6)";
#define EVP_sha1() __EVP_sha1(AmiSSLBase)
const EVP_MD * __EVP_sha256(__reg("a6") struct Library * ) = "\tjsr\t-10932(a6)";
#define EVP_sha256() __EVP_sha256(AmiSSLBase)
unsigned char * __SHA1(__reg("a6") struct Library * , __reg("a0") const unsigned char * d , __reg("d0") size_t n , __reg("a1") unsigned char * md ) = "\tjsr\t-10842(a6)";
#define SHA1(d, n, md) __SHA1(AmiSSLBase, (d), (n), (md))
unsigned char * __SHA256(__reg("a6") struct Library * , __reg("a0") const unsigned char * d , __reg("d0") size_t n , __reg("a1") unsigned char * md ) = "\tjsr\t-11244(a6)";
#define SHA256(d, n, md) __SHA256(AmiSSLBase, (d), (n), (md))
EVP_PKEY_CTX * __EVP_PKEY_CTX_new_id(__reg("a6") struct Library * , __reg("d0") int id , __reg("a0") ENGINE * e ) = "\tjsr\t-15312(a6)";
#define EVP_PKEY_CTX_new_id(id, e) __EVP_PKEY_CTX_new_id(AmiSSLBase, (id), (e))
int __EVP_PKEY_keygen_init(__reg("a6") struct Library * , __reg("a0") EVP_PKEY_CTX * ctx ) = "\tjsr\t-13692(a6)";
#define EVP_PKEY_keygen_init(ctx) __EVP_PKEY_keygen_init(AmiSSLBase, (ctx))
int __EVP_PKEY_CTX_set_rsa_keygen_bits(__reg("a6") struct Library * , __reg("a0") EVP_PKEY_CTX * ctx , __reg("d0") int bits ) = "\tjsr\t-25386(a6)";
#define EVP_PKEY_CTX_set_rsa_keygen_bits(ctx, bits) __EVP_PKEY_CTX_set_rsa_keygen_bits(AmiSSLBase, (ctx), (bits))
int __EVP_PKEY_keygen(__reg("a6") struct Library * , __reg("a0") EVP_PKEY_CTX * ctx , __reg("a1") EVP_PKEY ** ppkey ) = "\tjsr\t-13536(a6)";
#define EVP_PKEY_keygen(ctx, ppkey) __EVP_PKEY_keygen(AmiSSLBase, (ctx), (ppkey))
void __EVP_PKEY_CTX_free(__reg("a6") struct Library * , __reg("a0") EVP_PKEY_CTX * ctx ) = "\tjsr\t-14850(a6)";
#define EVP_PKEY_CTX_free(ctx) __EVP_PKEY_CTX_free(AmiSSLBase, (ctx))
void __EVP_PKEY_free(__reg("a6") struct Library * , __reg("a0") EVP_PKEY * pkey ) = "\tjsr\t-3546(a6)";
#define EVP_PKEY_free(pkey) __EVP_PKEY_free(AmiSSLBase, (pkey))
X509 * __X509_new(__reg("a6") struct Library * ) = "\tjsr\t-8088(a6)";
#define X509_new() __X509_new(AmiSSLBase)
void __X509_free(__reg("a6") struct Library * , __reg("a0") X509 * a ) = "\tjsr\t-8094(a6)";
#define X509_free(a) __X509_free(AmiSSLBase, (a))
int __X509_set_version(__reg("a6") struct Library * , __reg("a0") X509 * x , __reg("d0") long version ) = "\tjsr\t-8460(a6)";
#define X509_set_version(x, version) __X509_set_version(AmiSSLBase, (x), (version))
ASN1_INTEGER * __X509_get_serialNumber(__reg("a6") struct Library * , __reg("a0") X509 * x ) = "\tjsr\t-8472(a6)";
#define X509_get_serialNumber(x) __X509_get_serialNumber(AmiSSLBase, (x))
int __ASN1_INTEGER_set(__reg("a6") struct Library * , __reg("a0") ASN1_INTEGER * a , __reg("d0") long v ) = "\tjsr\t-972(a6)";
#define ASN1_INTEGER_set(a, v) __ASN1_INTEGER_set(AmiSSLBase, (a), (v))
ASN1_TIME * __X509_gmtime_adj(__reg("a6") struct Library * , __reg("a0") ASN1_TIME * s , __reg("d0") long adj ) = "\tjsr\t-7662(a6)";
#define X509_gmtime_adj(s, adj) __X509_gmtime_adj(AmiSSLBase, (s), (adj))
int __X509_set1_notBefore(__reg("a6") struct Library * , __reg("a0") X509 * x , __reg("a1") const ASN1_TIME * tm ) = "\tjsr\t-8502(a6)";
#define X509_set1_notBefore(x, tm) __X509_set1_notBefore(AmiSSLBase, (x), (tm))
int __X509_set1_notAfter(__reg("a6") struct Library * , __reg("a0") X509 * x , __reg("a1") const ASN1_TIME * tm ) = "\tjsr\t-8508(a6)";
#define X509_set1_notAfter(x, tm) __X509_set1_notAfter(AmiSSLBase, (x), (tm))
void __ASN1_STRING_free(__reg("a6") struct Library * , __reg("a0") ASN1_STRING * a ) = "\tjsr\t-204(a6)";
#define ASN1_STRING_free(a) __ASN1_STRING_free(AmiSSLBase, (a))
int __X509_set_pubkey(__reg("a6") struct Library * , __reg("a0") X509 * x , __reg("a1") EVP_PKEY * pkey ) = "\tjsr\t-8514(a6)";
#define X509_set_pubkey(x, pkey) __X509_set_pubkey(AmiSSLBase, (x), (pkey))
X509_NAME * __X509_get_subject_name(__reg("a6") struct Library * , __reg("a0") const X509 * a ) = "\tjsr\t-8496(a6)";
#define X509_get_subject_name(a) __X509_get_subject_name(AmiSSLBase, (a))
int __X509_NAME_add_entry_by_txt(__reg("a6") struct Library * , __reg("a0") X509_NAME * name , __reg("a1") const char * field , __reg("d0") int type , __reg("a2") const unsigned char * bytes , __reg("d1") int len , __reg("d2") int loc , __reg("d3") int set ) = "\tjsr\t-8844(a6)";
#define X509_NAME_add_entry_by_txt(name, field, type, bytes, len, loc, set) __X509_NAME_add_entry_by_txt(AmiSSLBase, (name), (field), (type), (bytes), (len), (loc), (set))
int __X509_set_issuer_name(__reg("a6") struct Library * , __reg("a0") X509 * x , __reg("a1") const X509_NAME * name ) = "\tjsr\t-8478(a6)";
#define X509_set_issuer_name(x, name) __X509_set_issuer_name(AmiSSLBase, (x), (name))
int __X509_sign(__reg("a6") struct Library * , __reg("a0") X509 * x , __reg("a1") EVP_PKEY * pkey , __reg("a2") const EVP_MD * md ) = "\tjsr\t-7464(a6)";
#define X509_sign(x, pkey, md) __X509_sign(AmiSSLBase, (x), (pkey), (md))
EVP_PKEY * __X509_get0_pubkey(__reg("a6") struct Library * , __reg("a0") const X509 * x ) = "\tjsr\t-17472(a6)";
#define X509_get0_pubkey(x) __X509_get0_pubkey(AmiSSLBase, (x))
void __X509_get0_signature(__reg("a6") struct Library * , __reg("a0") const ASN1_BIT_STRING ** psig , __reg("a1") const X509_ALGOR ** palg , __reg("a2") const X509 * x ) = "\tjsr\t-16026(a6)";
#define X509_get0_signature(psig, palg, x) __X509_get0_signature(AmiSSLBase, (psig), (palg), (x))
const unsigned char * __ASN1_STRING_get0_data(__reg("a6") struct Library * , __reg("a0") const ASN1_STRING * x ) = "\tjsr\t-19644(a6)";
#define ASN1_STRING_get0_data(x) __ASN1_STRING_get0_data(AmiSSLBase, (x))
int __ASN1_STRING_get_length(__reg("a6") struct Library * , __reg("a0") const ASN1_STRING * x ) = "\tjsr\t-32118(a6)";
#define ASN1_STRING_get_length(x) __ASN1_STRING_get_length(AmiSSLBase, (x))
const BIO_METHOD * __BIO_s_mem(__reg("a6") struct Library * ) = "\tjsr\t-1542(a6)";
#define BIO_s_mem() __BIO_s_mem(AmiSSLBase)
BIO * __BIO_new(__reg("a6") struct Library * , __reg("a0") const BIO_METHOD * type ) = "\tjsr\t-1398(a6)";
#define BIO_new(type) __BIO_new(AmiSSLBase, (type))
BIO * __BIO_new_mem_buf(__reg("a6") struct Library * , __reg("a0") const void * buf , __reg("d0") int len ) = "\tjsr\t-1548(a6)";
#define BIO_new_mem_buf(buf, len) __BIO_new_mem_buf(AmiSSLBase, (buf), (len))
int __BIO_free(__reg("a6") struct Library * , __reg("a0") BIO * a ) = "\tjsr\t-1404(a6)";
#define BIO_free(a) __BIO_free(AmiSSLBase, (a))
int __BIO_read(__reg("a6") struct Library * , __reg("a0") BIO * b , __reg("a1") void * data , __reg("d0") int dlen ) = "\tjsr\t-1416(a6)";
#define BIO_read(b, data, dlen) __BIO_read(AmiSSLBase, (b), (data), (dlen))
size_t __BIO_ctrl_pending(__reg("a6") struct Library * , __reg("a0") BIO * b ) = "\tjsr\t-1332(a6)";
#define BIO_ctrl_pending(b) __BIO_ctrl_pending(AmiSSLBase, (b))
int __PEM_write_bio_X509(__reg("a6") struct Library * , __reg("a0") BIO * bp , __reg("a1") const X509 * x ) = "\tjsr\t-4878(a6)";
#define PEM_write_bio_X509(bp, x) __PEM_write_bio_X509(AmiSSLBase, (bp), (x))
int __PEM_write_bio_PrivateKey(__reg("a6") struct Library * , __reg("a0") BIO * bp , __reg("a1") const EVP_PKEY * x , __reg("a2") const EVP_CIPHER * enc , __reg("a3") const unsigned char * kstr , __reg("d0") int klen , __reg("d1") void * cb , __reg("d2") void * u ) = "\tjsr\t-4980(a6)";
#define PEM_write_bio_PrivateKey(bp, x, enc, kstr, klen, cb, u) __PEM_write_bio_PrivateKey(AmiSSLBase, (bp), (x), (enc), (kstr), (klen), (cb), (u))
X509 * __PEM_read_bio_X509(__reg("a6") struct Library * , __reg("a0") BIO * bp , __reg("a1") X509 ** x , __reg("a2") void * cb , __reg("a3") void * u ) = "\tjsr\t-4872(a6)";
#define PEM_read_bio_X509(bp, x, cb, u) __PEM_read_bio_X509(AmiSSLBase, (bp), (x), (cb), (u))
EVP_PKEY * __PEM_read_bio_PrivateKey(__reg("a6") struct Library * , __reg("a0") BIO * bp , __reg("a1") EVP_PKEY ** x , __reg("a2") void * cb , __reg("a3") void * u ) = "\tjsr\t-4974(a6)";
#define PEM_read_bio_PrivateKey(bp, x, cb, u) __PEM_read_bio_PrivateKey(AmiSSLBase, (bp), (x), (cb), (u))
EVP_MD_CTX * __EVP_MD_CTX_new(__reg("a6") struct Library * ) = "\tjsr\t-17082(a6)";
#define EVP_MD_CTX_new() __EVP_MD_CTX_new(AmiSSLBase)
void __EVP_MD_CTX_free(__reg("a6") struct Library * , __reg("a0") EVP_MD_CTX * ctx ) = "\tjsr\t-17076(a6)";
#define EVP_MD_CTX_free(ctx) __EVP_MD_CTX_free(AmiSSLBase, (ctx))
int __EVP_DigestSignInit(__reg("a6") struct Library * , __reg("a0") EVP_MD_CTX * ctx , __reg("a1") EVP_PKEY_CTX ** pctx , __reg("a2") const EVP_MD * type , __reg("a3") ENGINE * e , __reg("d0") EVP_PKEY * pkey ) = "\tjsr\t-13542(a6)";
#define EVP_DigestSignInit(ctx, pctx, type, e, pkey) __EVP_DigestSignInit(AmiSSLBase, (ctx), (pctx), (type), (e), (pkey))
int __EVP_DigestSignUpdate(__reg("a6") struct Library * , __reg("a0") EVP_MD_CTX * ctx , __reg("a1") const void * data , __reg("d0") size_t dsize ) = "\tjsr\t-24342(a6)";
#define EVP_DigestSignUpdate(ctx, data, dsize) __EVP_DigestSignUpdate(AmiSSLBase, (ctx), (data), (dsize))
int __EVP_DigestSignFinal(__reg("a6") struct Library * , __reg("a0") EVP_MD_CTX * ctx , __reg("a1") unsigned char * sigret , __reg("a2") size_t * siglen ) = "\tjsr\t-14586(a6)";
#define EVP_DigestSignFinal(ctx, sigret, siglen) __EVP_DigestSignFinal(AmiSSLBase, (ctx), (sigret), (siglen))
int __EVP_DigestVerifyInit(__reg("a6") struct Library * , __reg("a0") EVP_MD_CTX * ctx , __reg("a1") EVP_PKEY_CTX ** pctx , __reg("a2") const EVP_MD * type , __reg("a3") ENGINE * e , __reg("d0") EVP_PKEY * pkey ) = "\tjsr\t-14250(a6)";
#define EVP_DigestVerifyInit(ctx, pctx, type, e, pkey) __EVP_DigestVerifyInit(AmiSSLBase, (ctx), (pctx), (type), (e), (pkey))
int __EVP_DigestVerifyUpdate(__reg("a6") struct Library * , __reg("a0") EVP_MD_CTX * ctx , __reg("a1") const void * data , __reg("d0") size_t dsize ) = "\tjsr\t-24348(a6)";
#define EVP_DigestVerifyUpdate(ctx, data, dsize) __EVP_DigestVerifyUpdate(AmiSSLBase, (ctx), (data), (dsize))
int __EVP_DigestVerifyFinal(__reg("a6") struct Library * , __reg("a0") EVP_MD_CTX * ctx , __reg("a1") const unsigned char * sig , __reg("d0") size_t siglen ) = "\tjsr\t-13806(a6)";
#define EVP_DigestVerifyFinal(ctx, sig, siglen) __EVP_DigestVerifyFinal(AmiSSLBase, (ctx), (sig), (siglen))


/* ===== Paso I3a: TLS con certificado de cliente sobre BIO de memoria =====
 *
 * Las lineas de funcion y sus #define estan COPIADAS TAL CUAL de Developer/include/inline/
 * amissl_protos.h del SDK 6.1 (no escritas a mano), y sus desplazamientos se comprobaron uno
 * a uno contra Developer/fd/amissl_lib.fd (bias + 6 por funcion). Solo se anadieron los
 * tipos opacos y las constantes de abajo. Ninguna toca un socket: la red la hace mltls.c.
 */
typedef struct ssl_st        SSL;
typedef struct ssl_ctx_st    SSL_CTX;
typedef struct ssl_method_st SSL_METHOD;

/* Resultados de SSL_get_error (ssl.h de OpenSSL 3.0). */
#define SSL_ERROR_NONE        0
#define SSL_ERROR_SSL         1
#define SSL_ERROR_WANT_READ   2
#define SSL_ERROR_WANT_WRITE  3
#define SSL_ERROR_SYSCALL     5
#define SSL_ERROR_ZERO_RETURN 6

SSL_CTX * __SSL_CTX_new(__reg("a6") struct Library * , __reg("a0") const SSL_METHOD * meth ) = "\tjsr\t-6072(a6)";
#define SSL_CTX_new(meth) __SSL_CTX_new(AmiSSLBase, (meth))
void __SSL_CTX_free(__reg("a6") struct Library * , __reg("a0") SSL_CTX * a ) = "\tjsr\t-6078(a6)";
#define SSL_CTX_free(a) __SSL_CTX_free(AmiSSLBase, (a))
const SSL_METHOD * __TLS_client_method(__reg("a6") struct Library * ) = "\tjsr\t-18132(a6)";
#define TLS_client_method() __TLS_client_method(AmiSSLBase)
long __SSL_CTX_ctrl(__reg("a6") struct Library * , __reg("a0") SSL_CTX * ctx , __reg("d0") int cmd , __reg("d1") long larg , __reg("a1") void * parg ) = "\tjsr\t-6630(a6)";
#define SSL_CTX_ctrl(ctx, cmd, larg, parg) __SSL_CTX_ctrl(AmiSSLBase, (ctx), (cmd), (larg), (parg))
int __SSL_CTX_use_certificate(__reg("a6") struct Library * , __reg("a0") SSL_CTX * ctx , __reg("a1") X509 * x ) = "\tjsr\t-6504(a6)";
#define SSL_CTX_use_certificate(ctx, x) __SSL_CTX_use_certificate(AmiSSLBase, (ctx), (x))
int __SSL_CTX_use_PrivateKey(__reg("a6") struct Library * , __reg("a0") SSL_CTX * ctx , __reg("a1") EVP_PKEY * pkey ) = "\tjsr\t-6492(a6)";
#define SSL_CTX_use_PrivateKey(ctx, pkey) __SSL_CTX_use_PrivateKey(AmiSSLBase, (ctx), (pkey))
int __SSL_CTX_check_private_key(__reg("a6") struct Library * , __reg("a0") const SSL_CTX * ctx ) = "\tjsr\t-6528(a6)";
#define SSL_CTX_check_private_key(ctx) __SSL_CTX_check_private_key(AmiSSLBase, (ctx))
SSL * __SSL_new(__reg("a6") struct Library * , __reg("a0") SSL_CTX * ctx ) = "\tjsr\t-6546(a6)";
#define SSL_new(ctx) __SSL_new(AmiSSLBase, (ctx))
void __SSL_free(__reg("a6") struct Library * , __reg("a0") SSL * ssl ) = "\tjsr\t-6582(a6)";
#define SSL_free(ssl) __SSL_free(AmiSSLBase, (ssl))
void __SSL_set_bio(__reg("a6") struct Library * , __reg("a0") SSL * s , __reg("a1") BIO * rbio , __reg("a2") BIO * wbio ) = "\tjsr\t-6204(a6)";
#define SSL_set_bio(s, rbio, wbio) __SSL_set_bio(AmiSSLBase, (s), (rbio), (wbio))
void __SSL_set_connect_state(__reg("a6") struct Library * , __reg("a0") SSL * s ) = "\tjsr\t-6756(a6)";
#define SSL_set_connect_state(s) __SSL_set_connect_state(AmiSSLBase, (s))
int __SSL_do_handshake(__reg("a6") struct Library * , __reg("a0") SSL * s ) = "\tjsr\t-6660(a6)";
#define SSL_do_handshake(s) __SSL_do_handshake(AmiSSLBase, (s))
int __SSL_read(__reg("a6") struct Library * , __reg("a0") SSL * ssl , __reg("a1") void * buf , __reg("d0") int num ) = "\tjsr\t-6600(a6)";
#define SSL_read(ssl, buf, num) __SSL_read(AmiSSLBase, (ssl), (buf), (num))
int __SSL_write(__reg("a6") struct Library * , __reg("a0") SSL * ssl , __reg("a1") const void * buf , __reg("d0") int num ) = "\tjsr\t-6612(a6)";
#define SSL_write(ssl, buf, num) __SSL_write(AmiSSLBase, (ssl), (buf), (num))
int __SSL_shutdown(__reg("a6") struct Library * , __reg("a0") SSL * s ) = "\tjsr\t-6678(a6)";
#define SSL_shutdown(s) __SSL_shutdown(AmiSSLBase, (s))
int __SSL_get_error(__reg("a6") struct Library * , __reg("a0") const SSL * s , __reg("d0") int ret_code ) = "\tjsr\t-6642(a6)";
#define SSL_get_error(s, ret_code) __SSL_get_error(AmiSSLBase, (s), (ret_code))
X509 * __SSL_get1_peer_certificate(__reg("a6") struct Library * , __reg("a0") const SSL * s ) = "\tjsr\t-6444(a6)";
#define SSL_get1_peer_certificate(s) __SSL_get1_peer_certificate(AmiSSLBase, (s))
int __X509_cmp(__reg("a6") struct Library * , __reg("a0") const X509 * a , __reg("a1") const X509 * b ) = "\tjsr\t-8718(a6)";
#define X509_cmp(a, b) __X509_cmp(AmiSSLBase, (a), (b))
int __BIO_write(__reg("a6") struct Library * , __reg("a0") BIO * b , __reg("a1") const void * data , __reg("d0") int dlen ) = "\tjsr\t-1428(a6)";
#define BIO_write(b, data, dlen) __BIO_write(AmiSSLBase, (b), (data), (dlen))
unsigned long __ERR_get_error(__reg("a6") struct Library * ) = "\tjsr\t-2718(a6)";
#define ERR_get_error() __ERR_get_error(AmiSSLBase)
void __ERR_clear_error(__reg("a6") struct Library * ) = "\tjsr\t-2748(a6)";
#define ERR_clear_error() __ERR_clear_error(AmiSSLBase)

#endif /* AMISSL_MIN_H */
