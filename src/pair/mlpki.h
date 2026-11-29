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
 * mlpki.h - cifrado y certificado de cliente para el emparejamiento (paso I1).
 *
 * Todo esto es AmiSSL (shared library, nada estatico). Las funciones se usan
 * con la AmiSSL ya abierta (ML_AmiSSLOpen, que hace initializePlatform) y desde
 * la tarea que la abrio o desde un hilo creado con PltCreateThread.
 *
 * SIN COMPILAR NI PROBAR en el Amiga.
 */
#ifndef ML_PKI_H
#define ML_PKI_H

/* Codigos de error (negativos). Los positivos son longitudes. */
#define ML_PKI_E_CRYPTO  (-1)   /* una funcion de AmiSSL fallo */
#define ML_PKI_E_SIZE    (-2)   /* el buffer de salida es pequeno */
#define ML_PKI_E_IO      (-3)   /* no se pudo leer o escribir un fichero */
#define ML_PKI_E_PEM     (-4)   /* el texto PEM no se entiende */
#define ML_PKI_E_ARGS    (-5)   /* argumentos invalidos */
#define ML_PKI_E_VERIFY  (-6)   /* la firma no corresponde (no es un fallo tecnico) */

const char *ML_PkiErrorText(int code);

/*
 * ML_Random - 'len' bytes aleatorios criptograficos (RAND_bytes de AmiSSL). Sal, desafios,
 * secretos y PIN del emparejamiento salen de aqui. 0 si va bien.
 */
int ML_Random(unsigned char *out, int len);

/* ---- Resumenes y AES-128-ECB --------------------------------------------------------- */

/* SHA-256 de 'len' bytes. 'out' = 32 bytes. 0 si va bien. */
int ML_Sha256(const void *data, int len, unsigned char out[32]);

/* SHA-1 de 'len' bytes. 'out' = 20 bytes. 0 si va bien. (Servidores GFE anteriores a la 7.) */
int ML_Sha1(const void *data, int len, unsigned char out[20]);

/*
 * AES-128 en modo ECB, SIN relleno: 'len' debe ser multiplo de 16 y 'key' son
 * 16 bytes. encrypt != 0 cifra, 0 descifra. 'in' y 'out' pueden ser el mismo
 * buffer. 0 si va bien. ECB es lo que exige el protocolo de emparejamiento
 * (no es una decision nuestra).
 */
int ML_AesEcb(int encrypt, const unsigned char key[16], const void *in, int len, void *out);

/* ---- Identidad del cliente: certificado X.509 autofirmado + clave RSA ------------------- */

#define ML_PEM_MAX 4096     /* un certificado RSA-2048 ronda 1,2 KB y la clave 1,7 KB */

typedef struct ML_Identity {
    char certPem[ML_PEM_MAX];   /* "-----BEGIN CERTIFICATE-----" ... */
    int  certLen;               /* bytes de certPem, sin NUL */
    char keyPem[ML_PEM_MAX];    /* "-----BEGIN PRIVATE KEY-----" ... (sin cifrar) */
    int  keyLen;
} ML_Identity;

/*
 * ML_IdentityGenerate - crea una clave RSA de 2048 bits y un certificado
 * autofirmado (SHA-256, CN "NVIDIA GameStream Client", serie 0, 10 anos), igual
 * que Moonlight Embedded. En el 68k emulado puede tardar de unos segundos a
 * decenas de segundos: es normal, pasa una sola vez.
 * 0 si va bien.
 */
int ML_IdentityGenerate(ML_Identity *id);

/*
 * ML_IdentitySave / ML_IdentityLoad - guardan y leen "client.pem" y
 * "client.key" en el cajon 'dir' (p. ej. "PROGDIR:Keys"); Save lo crea si hace
 * falta. Load comprueba ademas que los dos textos son PEM validos.
 */
int ML_IdentitySave(const ML_Identity *id, const char *dir);
int ML_IdentityLoad(ML_Identity *id, const char *dir);

/*
 * ML_CertSignature - igual que ML_IdentitySignature pero para cualquier certificado PEM
 * (el del servidor, en el emparejamiento: el paso 4 comprueba con su firma que el
 * servidor conoce el PIN).
 */
int ML_CertSignature(const char *certPem, int certLen, unsigned char *out, int outMax);

/*
 * Certificado del servidor ya emparejado: "server.pem" en el mismo cajon que la
 * identidad. Lo guarda el emparejamiento; I3 (TLS) lo usara para reconocer al servidor.
 * Save comprueba que 'pem' es un certificado; Load devuelve la longitud (con NUL).
 */
int ML_IdentitySaveServerCert(const char *pem, int len, const char *dir);
int ML_IdentityLoadServerCert(char *pem, int pemMax, const char *dir);

/*
 * Certificado de CADA servidor (0.1.122): "server-<clave>.pem" en el mismo cajon, con la clave de
 * ML_ServerKeyFile (mlserverkey.h) para @host y @port (0 = 47989). Asi se puede estar emparejado con varios
 * servidores a la vez con la misma identidad de cliente.
 * SaveFor: como Save, pero al fichero del servidor. LoadFor: lee el del servidor y, si no existe, el antiguo
 * "server.pem" (de antes de la 0.1.122); *legacy (puede ser NULL) vale 1 si salio del antiguo. Devuelve la
 * longitud (con NUL) o un error ML_PKI_E_*.
 */
int ML_IdentitySaveServerCertFor(const char *pem, int len, const char *dir, const char *host, unsigned long port);
int ML_IdentityLoadServerCertFor(char *pem, int pemMax, const char *dir, const char *host, unsigned long port, int *legacy);

/*
 * ML_IdentitySignature - copia en 'out' los bytes de la FIRMA del certificado
 * (el campo signatureValue, no la firma de un mensaje). El emparejamiento la
 * mezcla en el hash del paso 3. Devuelve la longitud (256 con RSA-2048) o un
 * error negativo.
 */
int ML_IdentitySignature(const ML_Identity *id, unsigned char *out, int outMax);

/*
 * ML_IdentitySign - firma 'msg' con la clave privada (RSA PKCS#1 v1.5 con
 * SHA-256). Devuelve la longitud de la firma (256) o un error negativo.
 */
int ML_IdentitySign(const ML_Identity *id, const void *msg, int len, unsigned char *sig, int sigMax);

/*
 * ML_CertVerify - comprueba que 'sig' es la firma RSA/SHA-256 de 'msg' hecha
 * con la clave publica del certificado PEM dado (el del servidor, en el
 * emparejamiento). 0 = valida, ML_PKI_E_VERIFY = no valida (cualquier motivo: mensaje
 * alterado, firma de otro, longitud mala), otro negativo = el certificado no se entiende.
 */
int ML_CertVerify(const char *certPem, int certLen, const void *msg, int len,
                  const unsigned char *sig, int sigLen);

#endif /* ML_PKI_H */
