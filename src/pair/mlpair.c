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
 * mlpair.c - emparejamiento: pasos 1 a 4 por HTTP claro (paso I2) y paso 5 por HTTPS (I3a).
 * Ver mlpair.h.
 *
 * Correspondencia con Moonlight Embedded 2.7.1 (libgamestream/client.c, gs_pair):
 *   Step1  -> primer snprintf de gs_pair  (phrase=getservercert)
 *   Step2  -> clientchallenge
 *   Step3  -> serverchallengeresp y la lectura de pairingsecret
 *   Step4  -> clientpairingsecret
 *   Step5  -> la peticion https ... phrase=pairchallenge del final de gs_pair
 *   Unpair -> gs_unpair
 *
 * Diferencias a proposito:
 *   - hex_to_bytes de Embedded no valida nada; aqui ML_HexToBytes rechaza basura.
 *   - Embedded descifra siempre 64 bytes de challengeresponse aunque lleguen 48
 *     (lee memoria sin inicializar); aqui se descifra solo lo recibido.
 *   - Se comprueba el hash del desafio (el servidor conoce el PIN), no solo la firma.
 *     Embedded no lo hace; el cliente Qt de Moonlight si (app/backend/nvpairingmanager.cpp,
 *     NvPairingManager::pair, leido en 0.1.45): mismo orden, primero la firma del secreto
 *     y luego el hash, y PIN_WRONG si no coincide.
 *
 * Para v < 7 (SHA-1) el hash se rellena con ceros hasta 32 bytes antes de cifrar.
 * Embedded y Qt mandan ahi 12 bytes sin inicializar; el servidor solo mira los 20 primeros.
 * Sin comprobar contra un GFE antiguo (Sunshine siempre dice 7).
 *
 * Pasos 1 a 4 probados en el Amiga (0.1.45); el 5, no. La logica se prueba en el PC con un
 * servidor falso (tests/host/pair/test_pairflow.c).
 */
#include <string.h>

#include "mlhex.h"
#include "mlpki.h"
#include "mlpair.h"
#include "../net/mlxml.h"
#include "../net/serverinfo.h"      /* ML_CLIENT_UNIQUEID */

#define SIG_MAX 512                 /* firma RSA hasta 4096 bits */

const char *ML_PairErrorText(int code)
{
    switch (code) {
    case ML_PAIR_OK:        return "sin error";
    case ML_PAIR_E_ARGS:    return "argumentos no validos (el PIN son 4 cifras)";
    case ML_PAIR_E_NET:     return "fallo de red";
    case ML_PAIR_E_HTTP:    return "el servidor contesto con un codigo HTTP distinto de 200";
    case ML_PAIR_E_STATUS:  return "respuesta del servidor no esperada (XML o status_code)";
    case ML_PAIR_E_REFUSED: return "el servidor rechaza el emparejamiento (paired=0)";
    case ML_PAIR_E_FORMAT:  return "dato del servidor mal formado (etiqueta, hexadecimal o longitud)";
    case ML_PAIR_E_SIZE:    return "un dato no cabe en los buffers";
    case ML_PAIR_E_CRYPTO:  return "fallo de AmiSSL";
    case ML_PAIR_E_MITM:    return "la firma del servidor no corresponde a su certificado (posible intermediario)";
    case ML_PAIR_E_PIN:     return "el servidor no demuestra conocer el PIN (PIN equivocado o servidor falso)";
    case ML_PAIR_E_BUSY:    return "el servidor ya esta emparejando otro cliente";
    case ML_PAIR_E_TLS:     return "fallo la conexion HTTPS del paso 5";
    default:                return "error desconocido";
    }
}

/* ---- Utilidades ------------------------------------------------------------------------- */

/* Anade s a dst (tamano size) en *o. 0 si no cabe. */
static int Cat(char *dst, int size, int *o, const char *s)
{
    int l = (int)strlen(s);

    if (*o + l >= size)
        return 0;
    memcpy(dst + *o, s, (size_t)l);
    *o += l;
    dst[*o] = 0;
    return 1;
}

static int MajorOf(const ML_PairConfig *c)
{
    return c->serverMajor >= 1 ? c->serverMajor : 7;
}

/* Resumen que usa el protocolo segun la version: SHA-256 (v >= 7) o SHA-1. out = 32 bytes
 * (el de SHA-1 se rellena con ceros). */
static int Digest(int major, const void *data, int len, unsigned char out[32])
{
    memset(out, 0, 32);
    return major >= 7 ? ML_Sha256(data, len, out) : ML_Sha1(data, len, out);
}

static int HashLen(int major)
{
    return major >= 7 ? 32 : 20;
}

static void Say(const ML_PairConfig *c, int step, const char *text)
{
    if (c->progress != NULL)
        c->progress(c->progressCtx, step, text);
}

/* Empieza la ruta: "<cmd>uniqueid=...&uuid=<32 hex nuevos>" y deja *o al final. */
static int PathBegin(ML_PairWork *w, int *o, const char *cmd)
{
    unsigned char r[16];
    char uuid[33];

    if (ML_Random(r, 16) != 0)
        return ML_PAIR_E_CRYPTO;
    ML_BytesToHex(r, 16, uuid);
    *o = 0;
    w->path[0] = 0;
    if (!Cat(w->path, (int)sizeof(w->path), o, cmd) ||
        !Cat(w->path, (int)sizeof(w->path), o, "uniqueid=" ML_CLIENT_UNIQUEID "&uuid=") ||
        !Cat(w->path, (int)sizeof(w->path), o, uuid))
        return ML_PAIR_E_SIZE;
    return 0;
}

/* Ruta de una orden de /pair: lo comun mas "&<param>=" (el valor lo anade el llamador). */
static int PairPath(ML_PairWork *w, int *o, const char *param)
{
    int rc = PathBegin(w, o, "/pair?");

    if (rc != 0)
        return rc;
    if (!Cat(w->path, (int)sizeof(w->path), o, "&devicename=roth&updateState=1&") ||
        !Cat(w->path, (int)sizeof(w->path), o, param) ||
        !Cat(w->path, (int)sizeof(w->path), o, "="))
        return ML_PAIR_E_SIZE;
    return 0;
}

/* Anade 'len' bytes de 'data' en hexadecimal a la ruta. */
static int PathHex(ML_PairWork *w, int *o, const void *data, int len)
{
    int cap = (int)sizeof(w->path);

    if (*o + 2 * len + 1 > cap)
        return ML_PAIR_E_SIZE;
    ML_BytesToHex((const unsigned char *)data, len, w->path + *o);
    *o += 2 * len;
    return 0;
}

/* Manda w->path al servidor y deja la respuesta en w->body. */
static int Send(const ML_PairConfig *c, ML_PairWork *w, ML_PairResult *r, int timeoutMs)
{
    int status = 0, rc;

    w->body[0] = 0;
    rc = c->get(c->getCtx, w->path, timeoutMs, w->body, (int)sizeof(w->body), &status);
    r->httpStatus = status;
    if (rc != 0) {
        r->netError = rc;
        return ML_PAIR_E_NET;
    }
    if (status != 200)
        return ML_PAIR_E_HTTP;
    return 0;
}

/* status_code="200" y <paired>1</paired>. */
static int CheckPaired(ML_PairWork *w)
{
    char v[16];

    if (!ML_XmlAttr(w->body, "root", "status_code", v, (int)sizeof(v)) || strcmp(v, "200") != 0)
        return ML_PAIR_E_STATUS;
    if (!ML_XmlTag(w->body, "paired", v, (int)sizeof(v)))
        return ML_PAIR_E_FORMAT;
    if (strcmp(v, "1") != 0)
        return ML_PAIR_E_REFUSED;
    return 0;
}

/*
 * Lee <tag> como hexadecimal y lo decodifica en out. Devuelve los bytes (>= 0) o un
 * ML_PAIR_E_* negativo. Una etiqueta que no cabe en w->tag es error, no se trunca.
 */
static int TagBytes(ML_PairWork *w, const char *tag, unsigned char *out, int outMax)
{
    int n, len;

    if (!ML_XmlTag(w->body, tag, w->tag, (int)sizeof(w->tag)))
        return ML_PAIR_E_FORMAT;
    n = (int)strlen(w->tag);
    if (n >= (int)sizeof(w->tag) - 1)
        return ML_PAIR_E_SIZE;
    len = ML_HexToBytes(w->tag, n, out, outMax);
    if (len < 0)
        return ML_PAIR_E_FORMAT;
    return len;
}

/* Datos que pasan de un paso al siguiente. */
typedef struct PairState {
    unsigned char salt[16];
    unsigned char key[16];          /* clave AES: resumen(sal + PIN)[0..15] */
    unsigned char challenge[16];    /* desafio del cliente */
    unsigned char serverChal[16];   /* desafio del servidor (paso 2) */
    unsigned char serverHash[32];   /* hash que manda el servidor (paso 2) */
    unsigned char clientSecret[16];
} PairState;

/* ---- Paso 1: getservercert -------------------------------------------------------------- */

static int Step1(const ML_Identity *id, const ML_PairConfig *c, ML_PairWork *w, ML_PairResult *r,
                 PairState *st)
{
    unsigned char salt_pin[20], dig[32];
    int o, rc, major = MajorOf(c);

    r->step = 1;
    if (ML_Random(st->salt, 16) != 0)
        return ML_PAIR_E_CRYPTO;
    if ((rc = PairPath(w, &o, "phrase=getservercert&salt")) != 0) return rc;
    if ((rc = PathHex(w, &o, st->salt, 16)) != 0) return rc;
    if (!Cat(w->path, (int)sizeof(w->path), &o, "&clientcert="))
        return ML_PAIR_E_SIZE;
    if ((rc = PathHex(w, &o, id->certPem, id->certLen)) != 0) return rc;

    Say(c, 1, "Esperando a que escribas el PIN en Sunshine...");
    if ((rc = Send(c, w, r, c->pinTimeoutMs)) != 0) return rc;
    if ((rc = CheckPaired(w)) != 0) return rc;

    /* certificado del servidor: hexadecimal de su PEM */
    rc = TagBytes(w, "plaincert", (unsigned char *)r->serverCert, ML_PEM_MAX - 1);
    if (rc < 0) return rc;
    if (rc == 0)                    /* Moonlight Qt: certificado vacio = otro emparejamiento en curso */
        return ML_PAIR_E_BUSY;
    if (rc < 27 || strncmp(r->serverCert, "-----BEGIN CERTIFICATE-----", 27) != 0)
        return ML_PAIR_E_FORMAT;
    r->serverCert[rc] = '\0';
    r->serverCertLen = rc;

    /* clave AES: los 16 primeros bytes de resumen(sal + PIN) */
    memcpy(salt_pin, st->salt, 16);
    memcpy(salt_pin + 16, c->pin, 4);
    if ((rc = Digest(major, salt_pin, 20, dig)) != 0) { r->pkiError = rc; return ML_PAIR_E_CRYPTO; }
    memcpy(st->key, dig, 16);
    return 0;
}

/* ---- Paso 2: clientchallenge ------------------------------------------------------------ */

static int Step2(const ML_PairConfig *c, ML_PairWork *w, ML_PairResult *r, PairState *st)
{
    unsigned char enc[16], dec[64];
    int o, rc, n, hl = HashLen(MajorOf(c));

    r->step = 2;
    if (ML_Random(st->challenge, 16) != 0)
        return ML_PAIR_E_CRYPTO;
    memcpy(enc, st->challenge, 16);
    if ((rc = ML_AesEcb(1, st->key, enc, 16, enc)) != 0) { r->pkiError = rc; return ML_PAIR_E_CRYPTO; }

    if ((rc = PairPath(w, &o, "clientchallenge")) != 0) return rc;
    if ((rc = PathHex(w, &o, enc, 16)) != 0) return rc;
    Say(c, 2, "Desafio del cliente...");
    if ((rc = Send(c, w, r, c->timeoutMs)) != 0) return rc;
    if ((rc = CheckPaired(w)) != 0) return rc;

    /* challengeresponse: hash (32 o 20 B) + desafio del servidor (16 B), cifrado en bloques */
    n = TagBytes(w, "challengeresponse", dec, (int)sizeof(dec));
    if (n < 0) return n;
    if (n % 16 != 0 || n < hl + 16)
        return ML_PAIR_E_FORMAT;
    if ((rc = ML_AesEcb(0, st->key, dec, n, dec)) != 0) { r->pkiError = rc; return ML_PAIR_E_CRYPTO; }
    memset(st->serverHash, 0, sizeof(st->serverHash));
    memcpy(st->serverHash, dec, (size_t)hl);
    memcpy(st->serverChal, dec + hl, 16);
    return 0;
}

/* ---- Paso 3: serverchallengeresp y secreto del servidor --------------------------------- */

static int Step3(const ML_Identity *id, const ML_PairConfig *c, ML_PairWork *w, ML_PairResult *r,
                 PairState *st)
{
    unsigned char mat[16 + SIG_MAX + 16], hash[32], sig[SIG_MAX], psec[16 + SIG_MAX];
    int o, rc, n, sl, major = MajorOf(c), hl = HashLen(major);

    r->step = 3;
    if (ML_Random(st->clientSecret, 16) != 0)
        return ML_PAIR_E_CRYPTO;
    /* hash(desafio del servidor + firma de MI certificado + mi secreto), cifrado */
    sl = ML_IdentitySignature(id, sig, (int)sizeof(sig));
    if (sl < 0) { r->pkiError = sl; return ML_PAIR_E_CRYPTO; }
    memcpy(mat, st->serverChal, 16);
    memcpy(mat + 16, sig, (size_t)sl);
    memcpy(mat + 16 + sl, st->clientSecret, 16);
    if ((rc = Digest(major, mat, 16 + sl + 16, hash)) != 0) { r->pkiError = rc; return ML_PAIR_E_CRYPTO; }
    if ((rc = ML_AesEcb(1, st->key, hash, 32, hash)) != 0) { r->pkiError = rc; return ML_PAIR_E_CRYPTO; }

    if ((rc = PairPath(w, &o, "serverchallengeresp")) != 0) return rc;
    if ((rc = PathHex(w, &o, hash, 32)) != 0) return rc;
    Say(c, 3, "Respuesta al desafio del servidor...");
    if ((rc = Send(c, w, r, c->timeoutMs)) != 0) return rc;
    if ((rc = CheckPaired(w)) != 0) return rc;

    /* pairingsecret: secreto del servidor (16 B) + su firma */
    n = TagBytes(w, "pairingsecret", psec, (int)sizeof(psec));
    if (n < 0) return n;
    if (n <= 16)
        return ML_PAIR_E_FORMAT;

    /* 1. la firma es de la clave del certificado del servidor; si no, intermediario */
    rc = ML_CertVerify(r->serverCert, r->serverCertLen, psec, 16, psec + 16, n - 16);
    if (rc == ML_PKI_E_VERIFY) return ML_PAIR_E_MITM;
    if (rc != 0) { r->pkiError = rc; return ML_PAIR_E_CRYPTO; }

    /* 2. el servidor conoce el PIN: hash(MI desafio + firma de SU certificado + su secreto)
     *    tiene que ser el hash que mando en el paso 2 */
    sl = ML_CertSignature(r->serverCert, r->serverCertLen, sig, (int)sizeof(sig));
    if (sl < 0) { r->pkiError = sl; return ML_PAIR_E_CRYPTO; }
    memcpy(mat, st->challenge, 16);
    memcpy(mat + 16, sig, (size_t)sl);
    memcpy(mat + 16 + sl, psec, 16);
    if ((rc = Digest(major, mat, 16 + sl + 16, hash)) != 0) { r->pkiError = rc; return ML_PAIR_E_CRYPTO; }
    if (memcmp(hash, st->serverHash, (size_t)hl) != 0)
        return ML_PAIR_E_PIN;
    return 0;
}

/* ---- Paso 4: clientpairingsecret -------------------------------------------------------- */

static int Step4(const ML_Identity *id, const ML_PairConfig *c, ML_PairWork *w, ML_PairResult *r,
                 PairState *st)
{
    unsigned char out[16 + SIG_MAX];
    int o, rc, n;

    r->step = 4;
    memcpy(out, st->clientSecret, 16);
    n = ML_IdentitySign(id, st->clientSecret, 16, out + 16, (int)sizeof(out) - 16);
    if (n < 0) { r->pkiError = n; return ML_PAIR_E_CRYPTO; }

    if ((rc = PairPath(w, &o, "clientpairingsecret")) != 0) return rc;
    if ((rc = PathHex(w, &o, out, 16 + n)) != 0) return rc;
    Say(c, 4, "Secreto del cliente...");
    if ((rc = Send(c, w, r, c->timeoutMs)) != 0) return rc;
    return CheckPaired(w);
}

/* ---- Paso 5: pairchallenge, por HTTPS con el certificado de cliente ------------------------- */

/*
 * Sin calculo: solo prueba que el servidor nos reconoce por HTTPS con el certificado que le
 * dimos. El certificado que debe presentar es el que llego en el paso 1 (r->serverCert).
 */
static int Step5(const ML_PairConfig *c, ML_PairWork *w, ML_PairResult *r)
{
    int o, rc, status = 0;

    r->step = 5;
    if ((rc = PairPath(w, &o, "phrase")) != 0) return rc;      /* ...&phrase= */
    if (!Cat(w->path, (int)sizeof(w->path), &o, "pairchallenge"))
        return ML_PAIR_E_SIZE;
    Say(c, 5, "Comprobacion por HTTPS con el certificado de cliente...");

    w->body[0] = 0;
    rc = c->getSecure(c->getSecureCtx, r->serverCert, r->serverCertLen, w->path, c->timeoutMs,
                      w->body, (int)sizeof(w->body), &status);
    r->httpStatus = status;
    if (rc != 0) {
        r->netError = rc;
        return ML_PAIR_E_TLS;
    }
    if (status != 200)
        return ML_PAIR_E_HTTP;
    return CheckPaired(w);
}

/* ---- Entradas publicas ------------------------------------------------------------------ */

int ML_PairUnpair(const ML_PairConfig *c, ML_PairWork *w, ML_PairResult *r)
{
    int o, rc;

    if (c == NULL || c->get == NULL || w == NULL || r == NULL)
        return ML_PAIR_E_ARGS;
    if ((rc = PathBegin(w, &o, "/unpair?")) != 0)
        return rc;
    Say(c, 0, "Desemparejando...");
    r->unpairSecure = 0;

    /* 1. por HTTPS con el certificado de cliente: el unico que Sunshine parece atender */
    if (c->getSecure != NULL && c->unpairCert != NULL && c->unpairCertLen > 0) {
        int status = 0;

        w->body[0] = 0;
        if (c->getSecure(c->getSecureCtx, c->unpairCert, c->unpairCertLen, w->path, c->timeoutMs,
                         w->body, (int)sizeof(w->body), &status) == 0 && status == 200)
            r->unpairSecure = 1;
    }
    /* 2. siempre tambien por HTTP claro (es lo que hace Moonlight Embedded con GFE) */
    rc = Send(c, w, r, c->timeoutMs);
    return r->unpairSecure ? 0 : rc;
}

static int PinOk(const char *pin)
{
    int i;

    for (i = 0; i < 4; i++)
        if (pin[i] < '0' || pin[i] > '9')
            return 0;
    return pin[4] == '\0';
}

int ML_PairRun(const ML_Identity *id, const ML_PairConfig *c, ML_PairWork *w, ML_PairResult *r)
{
    PairState st;
    int rc;

    if (r == NULL)
        return ML_PAIR_E_ARGS;
    memset(r, 0, sizeof(*r));
    if (id == NULL || c == NULL || w == NULL || c->get == NULL || !PinOk(c->pin) ||
        id->certLen <= 0 || id->keyLen <= 0)
        return ML_PAIR_E_ARGS;
    memset(&st, 0, sizeof(st));

    rc = Step1(id, c, w, r, &st);
    if (rc == 0) rc = Step2(c, w, r, &st);
    if (rc == 0) rc = Step3(id, c, w, r, &st);
    if (rc == 0) rc = Step4(id, c, w, r, &st);
    if (rc == 0 && c->getSecure != NULL) rc = Step5(c, w, r);

    if (rc == 0) {
        r->step = 0;
    } else {
        ML_PairResult tmp;
        ML_PairConfig cu = *c;

        /* deshacer lo hecho; el resultado del /unpair no importa. Si ya tenemos el certificado
         * del servidor (paso 1) se intenta tambien por HTTPS; si el servidor aun no nos conoce, el
         * apreton TLS falla y no pasa nada. */
        if (r->serverCertLen > 0) {
            cu.unpairCert = r->serverCert;
            cu.unpairCertLen = r->serverCertLen;
        }
        memset(&tmp, 0, sizeof(tmp));
        ML_PairUnpair(&cu, w, &tmp);
        r->unpairSent = 1;
        r->unpairSecure = tmp.unpairSecure;
        r->serverCertLen = 0;           /* no dejar el certificado de un servidor no verificado */
        memset(r->serverCert, 0, sizeof(r->serverCert));
    }
    memset(&st, 0, sizeof(st));         /* clave AES y secretos fuera de la pila */
    return rc;
}
