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
 * mlident.c - identidad del cliente: clave RSA, certificado, firmas (paso I1).
 *
 * Ver mlpki.h. Sigue a Moonlight Embedded:
 *   - mkcert.c        -> ML_IdentityGenerate
 *   - client.c sign_it()          -> ML_IdentitySign
 *   - client.c verifySignature()  -> ML_CertVerify
 *   - client.c X509_get0_signature -> ML_IdentitySignature
 * Diferencia: no se crea el PKCS#12 (client.p12) porque lo necesita libcurl y
 * aqui el TLS sera de AmiSSL, que toma el certificado y la clave directamente.
 *
 * Requiere la AmiSSL abierta (ML_AmiSSLOpen). SIN COMPILAR NI PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include <string.h>

#include "amissl_min.h"
#include "mlpki.h"
#include "mlserverkey.h"

#define KEY_BITS     2048
#define CERT_YEARS   10
#define CERT_SECONDS (60L * 60L * 24L * 365L * CERT_YEARS)   /* 315 360 000: cabe en 32 bits */
#define CERT_CN      "NVIDIA GameStream Client"

#define FILE_CERT "client.pem"
#define FILE_KEY  "client.key"
#define FILE_SERVER "server.pem"

/* ---- PEM <-> objetos, siempre por BIO de memoria (sin FILE*) ------------------------------ */

/* Vuelca un BIO de memoria en 'out'. Devuelve la longitud o un error. */
static int DrainBio(BIO *b, char *out, int outMax)
{
    size_t n = BIO_ctrl_pending(b);

    if (n == 0 || (int)n >= outMax)        /* sin sitio para el NUL */
        return ML_PKI_E_SIZE;
    if (BIO_read(b, out, (int)n) != (int)n)
        return ML_PKI_E_CRYPTO;
    out[n] = '\0';
    return (int)n;
}

static EVP_PKEY *ReadKey(const char *pem, int len)
{
    BIO *b = BIO_new_mem_buf(pem, len);
    EVP_PKEY *k;

    if (b == NULL)
        return NULL;
    k = PEM_read_bio_PrivateKey(b, NULL, NULL, NULL);
    BIO_free(b);
    return k;
}

static X509 *ReadCert(const char *pem, int len)
{
    BIO *b = BIO_new_mem_buf(pem, len);
    X509 *x;

    if (b == NULL)
        return NULL;
    x = PEM_read_bio_X509(b, NULL, NULL, NULL);
    BIO_free(b);
    return x;
}

/* ---- Generar -------------------------------------------------------------------------- */

/* Pone notBefore = ahora y notAfter = ahora + CERT_SECONDS. 0 si va bien. */
static int SetValidity(X509 *x)
{
    ASN1_TIME *before = X509_gmtime_adj(NULL, 0);
    ASN1_TIME *after  = X509_gmtime_adj(NULL, CERT_SECONDS);
    int ok = before != NULL && after != NULL
          && X509_set1_notBefore(x, before) == 1
          && X509_set1_notAfter(x, after) == 1;

    if (before != NULL) ASN1_STRING_free(before);
    if (after != NULL)  ASN1_STRING_free(after);
    return ok ? 0 : ML_PKI_E_CRYPTO;
}

int ML_IdentityGenerate(ML_Identity *id)
{
    EVP_PKEY_CTX *kc = NULL;
    EVP_PKEY *pk = NULL;
    X509 *x = NULL;
    BIO *b = NULL;
    int rc = ML_PKI_E_CRYPTO, n;

    if (id == NULL)
        return ML_PKI_E_ARGS;
    memset(id, 0, sizeof(*id));

    /* 1. Clave RSA. El unico paso lento. */
    kc = EVP_PKEY_CTX_new_id(ML_EVP_PKEY_RSA, NULL);
    if (kc == NULL
        || EVP_PKEY_keygen_init(kc) != 1
        || EVP_PKEY_CTX_set_rsa_keygen_bits(kc, KEY_BITS) <= 0
        || EVP_PKEY_keygen(kc, &pk) != 1 || pk == NULL)
        goto done;

    /* 2. Certificado autofirmado. */
    x = X509_new();
    if (x == NULL
        || X509_set_version(x, 2) != 1                      /* X.509 v3 */
        || ASN1_INTEGER_set(X509_get_serialNumber(x), 0) != 1
        || SetValidity(x) != 0
        || X509_set_pubkey(x, pk) != 1)
        goto done;

    {
        X509_NAME *name = X509_get_subject_name(x);

        if (name == NULL
            || X509_NAME_add_entry_by_txt(name, "CN", ML_MBSTRING_ASC,
                                          (const unsigned char *)CERT_CN, -1, -1, 0) != 1
            || X509_set_issuer_name(x, name) != 1)         /* autofirmado: emisor = sujeto */
            goto done;
    }
    if (X509_sign(x, pk, EVP_sha256()) <= 0)
        goto done;

    /* 3. A texto PEM. */
    b = BIO_new(BIO_s_mem());
    if (b == NULL || PEM_write_bio_X509(b, x) != 1)
        goto done;
    n = DrainBio(b, id->certPem, ML_PEM_MAX);
    if (n < 0) { rc = n; goto done; }
    id->certLen = n;
    BIO_free(b);

    b = BIO_new(BIO_s_mem());
    if (b == NULL || PEM_write_bio_PrivateKey(b, pk, NULL, NULL, 0, NULL, NULL) != 1)
        goto done;
    n = DrainBio(b, id->keyPem, ML_PEM_MAX);
    if (n < 0) { rc = n; goto done; }
    id->keyLen = n;
    rc = 0;

done:
    if (b != NULL)  BIO_free(b);
    if (x != NULL)  X509_free(x);
    if (pk != NULL) EVP_PKEY_free(pk);
    if (kc != NULL) EVP_PKEY_CTX_free(kc);
    if (rc != 0)
        memset(id, 0, sizeof(*id));     /* no dejar a medias una clave privada */
    return rc;
}

/* ---- Guardar y cargar ------------------------------------------------------------------- */

/* dir + nombre en 'out' (con '/' solo si hace falta: "PROGDIR:" + "x" o "DH0:Keys" + "/x"). */
static int JoinPath(const char *dir, const char *name, char *out, int outMax)
{
    int d = (int)strlen(dir), n = (int)strlen(name);
    int sep = (d > 0 && dir[d - 1] != ':' && dir[d - 1] != '/') ? 1 : 0;

    if (d + sep + n + 1 > outMax)
        return ML_PKI_E_SIZE;
    memcpy(out, dir, d);
    if (sep) out[d] = '/';
    memcpy(out + d + sep, name, n + 1);
    return 0;
}

static int WriteFile(const char *path, const char *data, int len)
{
    BPTR fh = Open((STRPTR)path, MODE_NEWFILE);
    LONG w;

    if (fh == 0)
        return ML_PKI_E_IO;
    w = Write(fh, (APTR)data, len);
    if (!Close(fh) || w != len)
        return ML_PKI_E_IO;
    return 0;
}

/* Lee el fichero entero en 'out' (con NUL). Si no cabe, ML_PKI_E_SIZE. Devuelve la longitud. */
static int ReadFile(const char *path, char *out, int outMax)
{
    BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
    LONG r;

    if (fh == 0)
        return ML_PKI_E_IO;
    r = Read(fh, out, outMax - 1);
    Close(fh);
    if (r < 0)
        return ML_PKI_E_IO;
    if (r == outMax - 1)                /* puede haber mas: no se arriesga */
        return ML_PKI_E_SIZE;
    out[r] = '\0';
    return (int)r;
}

/* Crea el cajon si no existe. */
static int EnsureDir(const char *dir)
{
    BPTR lock = Lock((STRPTR)dir, ACCESS_READ);

    if (lock != 0) {
        UnLock(lock);
        return 0;
    }
    lock = CreateDir((STRPTR)dir);
    if (lock == 0)
        return ML_PKI_E_IO;
    UnLock(lock);
    return 0;
}

int ML_IdentitySave(const ML_Identity *id, const char *dir)
{
    char path[256];
    int rc;

    if (id == NULL || dir == NULL || id->certLen <= 0 || id->keyLen <= 0)
        return ML_PKI_E_ARGS;

    if ((rc = EnsureDir(dir)) != 0)
        return rc;

    if ((rc = JoinPath(dir, FILE_CERT, path, sizeof(path))) != 0) return rc;
    if ((rc = WriteFile(path, id->certPem, id->certLen)) != 0) return rc;
    if ((rc = JoinPath(dir, FILE_KEY, path, sizeof(path))) != 0) return rc;
    return WriteFile(path, id->keyPem, id->keyLen);
}

int ML_IdentityLoad(ML_Identity *id, const char *dir)
{
    char path[256];
    X509 *x;
    EVP_PKEY *k;
    int rc;

    if (id == NULL || dir == NULL)
        return ML_PKI_E_ARGS;
    memset(id, 0, sizeof(*id));

    if ((rc = JoinPath(dir, FILE_CERT, path, sizeof(path))) != 0) return rc;
    if ((rc = ReadFile(path, id->certPem, ML_PEM_MAX)) < 0) goto fail;
    id->certLen = rc;
    if ((rc = JoinPath(dir, FILE_KEY, path, sizeof(path))) != 0) goto fail;
    if ((rc = ReadFile(path, id->keyPem, ML_PEM_MAX)) < 0) goto fail;
    id->keyLen = rc;

    /* Comprobar que los dos son PEM de verdad (un fichero a medias no debe pasar). */
    x = ReadCert(id->certPem, id->certLen);
    if (x == NULL) { rc = ML_PKI_E_PEM; goto fail; }
    X509_free(x);
    k = ReadKey(id->keyPem, id->keyLen);
    if (k == NULL) { rc = ML_PKI_E_PEM; goto fail; }
    EVP_PKEY_free(k);
    return 0;

fail:
    memset(id, 0, sizeof(*id));
    return rc;
}

int ML_IdentitySaveServerCert(const char *pem, int len, const char *dir)
{
    char path[256];
    X509 *x;
    int rc;

    if (pem == NULL || dir == NULL || len <= 0)
        return ML_PKI_E_ARGS;
    x = ReadCert(pem, len);                 /* que sea un certificado de verdad */
    if (x == NULL)
        return ML_PKI_E_PEM;
    X509_free(x);
    if ((rc = EnsureDir(dir)) != 0)
        return rc;
    if ((rc = JoinPath(dir, FILE_SERVER, path, sizeof(path))) != 0)
        return rc;
    return WriteFile(path, pem, len);
}

int ML_IdentityLoadServerCert(char *pem, int pemMax, const char *dir)
{
    char path[256];
    X509 *x;
    int rc;

    if (pem == NULL || dir == NULL || pemMax < 2)
        return ML_PKI_E_ARGS;
    if ((rc = JoinPath(dir, FILE_SERVER, path, sizeof(path))) != 0)
        return rc;
    if ((rc = ReadFile(path, pem, pemMax)) < 0)
        return rc;
    x = ReadCert(pem, rc);
    if (x == NULL)
        return ML_PKI_E_PEM;
    X509_free(x);
    return rc;
}

/* ---- Certificado de cada servidor (0.1.122) -------------------------------- */

int ML_IdentitySaveServerCertFor(const char *pem, int len, const char *dir, const char *host, unsigned long port)
{
    char name[40];
    char path[256];
    X509 *x;
    int rc;

    if (pem == NULL || dir == NULL || host == NULL || len <= 0)
        return ML_PKI_E_ARGS;
    if (ML_ServerKeyFile(host, port, name, (int)sizeof(name)) < 0)
        return ML_PKI_E_ARGS;
    x = ReadCert(pem, len);
    if (x == NULL)
        return ML_PKI_E_PEM;
    X509_free(x);
    if ((rc = EnsureDir(dir)) != 0)
        return rc;
    if ((rc = JoinPath(dir, name, path, sizeof(path))) != 0)
        return rc;
    return WriteFile(path, pem, len);
}

int ML_IdentityLoadServerCertFor(char *pem, int pemMax, const char *dir, const char *host, unsigned long port, int *legacy)
{
    char name[40];
    char path[256];
    X509 *x;
    int rc;

    if (legacy != NULL)
        *legacy = 0;
    if (pem == NULL || dir == NULL || host == NULL || pemMax < 2)
        return ML_PKI_E_ARGS;
    if (ML_ServerKeyFile(host, port, name, (int)sizeof(name)) < 0)
        return ML_PKI_E_ARGS;
    if ((rc = JoinPath(dir, name, path, sizeof(path))) != 0)
        return rc;
    rc = ReadFile(path, pem, pemMax);
    if (rc < 0) {
        /* sin fichero propio: el antiguo server.pem (compatibilidad) */
        rc = ML_IdentityLoadServerCert(pem, pemMax, dir);
        if (rc > 0 && legacy != NULL)
            *legacy = 1;
        return rc;
    }
    x = ReadCert(pem, rc);
    if (x == NULL)
        return ML_PKI_E_PEM;
    X509_free(x);
    return rc;
}

/* ---- Firmas ----------------------------------------------------------------------------- */

int ML_IdentitySignature(const ML_Identity *id, unsigned char *out, int outMax)
{
    if (id == NULL)
        return ML_PKI_E_ARGS;
    return ML_CertSignature(id->certPem, id->certLen, out, outMax);
}

int ML_CertSignature(const char *certPem, int certLen, unsigned char *out, int outMax)
{
    X509 *x;
    const ASN1_BIT_STRING *sig = NULL;
    int n;

    if (certPem == NULL || out == NULL || certLen <= 0)
        return ML_PKI_E_ARGS;
    x = ReadCert(certPem, certLen);
    if (x == NULL)
        return ML_PKI_E_PEM;

    X509_get0_signature(&sig, NULL, x);     /* apunta dentro de x: no se libera aparte */
    n = (sig != NULL) ? ASN1_STRING_get_length(sig) : 0;
    if (n <= 0) {
        X509_free(x);
        return ML_PKI_E_CRYPTO;
    }
    if (n > outMax) {
        X509_free(x);
        return ML_PKI_E_SIZE;
    }
    memcpy(out, ASN1_STRING_get0_data(sig), n);
    X509_free(x);
    return n;
}

int ML_IdentitySign(const ML_Identity *id, const void *msg, int len, unsigned char *sig, int sigMax)
{
    EVP_PKEY *k;
    EVP_MD_CTX *c;
    size_t need = 0;
    int rc = ML_PKI_E_CRYPTO;

    if (id == NULL || msg == NULL || len < 0 || sig == NULL)
        return ML_PKI_E_ARGS;
    k = ReadKey(id->keyPem, id->keyLen);
    if (k == NULL)
        return ML_PKI_E_PEM;
    c = EVP_MD_CTX_new();
    if (c == NULL) {
        EVP_PKEY_free(k);
        return ML_PKI_E_CRYPTO;
    }

    /* Primero se pregunta el tamano (sigret = NULL), luego se firma. */
    if (EVP_DigestSignInit(c, NULL, EVP_sha256(), NULL, k) == 1
        && EVP_DigestSignUpdate(c, msg, (size_t)len) == 1
        && EVP_DigestSignFinal(c, NULL, &need) == 1
        && need > 0) {
        if ((int)need > sigMax) {
            rc = ML_PKI_E_SIZE;
        } else if (EVP_DigestSignFinal(c, sig, &need) == 1) {
            rc = (int)need;
        }
    }

    EVP_MD_CTX_free(c);
    EVP_PKEY_free(k);
    return rc;
}

int ML_CertVerify(const char *certPem, int certLen, const void *msg, int len,
                  const unsigned char *sig, int sigLen)
{
    X509 *x;
    EVP_PKEY *pub;          /* de x, sin referencia propia: NO se libera */
    EVP_MD_CTX *c;
    int rc = ML_PKI_E_CRYPTO;

    if (certPem == NULL || msg == NULL || len < 0 || sig == NULL || sigLen <= 0)
        return ML_PKI_E_ARGS;
    x = ReadCert(certPem, certLen);
    if (x == NULL)
        return ML_PKI_E_PEM;
    pub = X509_get0_pubkey(x);
    c = EVP_MD_CTX_new();
    if (pub == NULL || c == NULL) {
        if (c != NULL) EVP_MD_CTX_free(c);
        X509_free(x);
        return ML_PKI_E_CRYPTO;
    }

    if (EVP_DigestVerifyInit(c, NULL, EVP_sha256(), NULL, pub) == 1
        && EVP_DigestVerifyUpdate(c, msg, (size_t)len) == 1) {
        /* 1 = valida. 0 o menos = no valida (OpenSSL da 0 o -1 segun el motivo, p. ej. una
         * firma de longitud equivocada); Moonlight Embedded tambien lo trata como "> 0". */
        rc = (EVP_DigestVerifyFinal(c, sig, (size_t)sigLen) == 1) ? 0 : ML_PKI_E_VERIFY;
    }

    EVP_MD_CTX_free(c);
    X509_free(x);
    return rc;
}
