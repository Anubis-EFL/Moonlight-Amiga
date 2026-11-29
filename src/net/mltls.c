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
 * mltls.c - sesion TLS con certificado de cliente sobre un ML_NetIo. Ver mltls.h.
 * Solo usa AmiSSL (amissl_min.h): no toca sockets ni AmigaOS, asi que la misma
 * logica se prueba en el PC con OpenSSL de verdad (tests/host/net/test_tls.c).
 *
 * Como funciona el apreton sin red en AmiSSL: SSL_do_handshake trabaja sobre dos BIO de
 * memoria. Si necesita datos del servidor y 'rbio' esta vacio, devuelve SSL_ERROR_WANT_READ;
 * entonces se leen bytes de la red y se meten en 'rbio'. Todo lo que AmiSSL quiere mandar se
 * acumula en 'wbio' y se vacia a la red despues de CADA llamada (tambien tras un apreton
 * correcto: el mensaje Finished del cliente sale en esa ultima llamada).
 *
 * Antes de cada llamada a SSL_* se vacia la cola de errores de AmiSSL (ERR_clear_error):
 * SSL_get_error la mira y un error viejo daria un diagnostico falso.
 */
#include <string.h>

#include "amissl_min.h"
#include "mlhttp.h"
#include "mltls.h"

/* Valores de OpenSSL 3.0 (ssl.h / tls1.h): SSL_CTX_set_min_proto_version(ctx, v) es la macro
 * SSL_CTX_ctrl(ctx, SSL_CTRL_SET_MIN_PROTO_VERSION, v, NULL). tests/host/net/test_tls.c
 * comprueba estos dos numeros contra el ssl.h real del PC. */
#define ML_SSL_CTRL_SET_MIN_PROTO_VERSION 123
#define ML_TLS1_2_VERSION                 0x0303

const char *ML_TlsErrorText(int code)
{
	switch (code) {
	case ML_TLS_E_ARGS:         return "argumentos no validos para TLS";
	case ML_TLS_E_HANDSHAKE:    return "fallo el apreton TLS (el servidor cerro o no lo acepto)";
	case ML_TLS_E_PIN:          return "el certificado del servidor NO es el que se guardo al emparejar";
	case ML_TLS_E_NOSERVERCERT: return "no hay certificado del servidor guardado (server.pem) o no se lee";
	case ML_TLS_E_IDENTITY:     return "no se pudo cargar el certificado o la clave de cliente";
	case ML_TLS_E_CRYPTO:       return "AmiSSL no pudo crear la sesion TLS";
	case ML_TLS_E_PROTOCOL:     return "error de TLS tras el apreton (el servidor rechaza este cliente?)";
	default:                    return ML_HttpErrorText(code);
	}
}

/* ---- Entre los BIO de memoria y la red ------------------------------------------------------ */

/* Pasa a un codigo de ML_HttpErrorText un error de ML_NetIo. */
static int IoToHttp(int ioErr, int sending)
{
	if (ioErr == ML_IO_TIMEOUT)
		return ML_HTTP_ERR_TIMEOUT;
	return sending ? ML_HTTP_ERR_SEND : ML_HTTP_ERR_RECV;
}

/* Vacia 'wbio' a la red. 0, o ML_IO_ERROR / ML_IO_TIMEOUT. */
static int PumpOut(ML_TlsSession *s)
{
	while (BIO_ctrl_pending(s->wbio) > 0) {
		int n = BIO_read(s->wbio, s->pump, ML_TLS_PUMP);
		int r;

		if (n <= 0)
			break;
		r = s->raw->send(s->raw->ctx, s->pump, n);
		if (r != n)
			return r == ML_IO_TIMEOUT ? ML_IO_TIMEOUT : ML_IO_ERROR;
	}
	return 0;
}

/* Lee de la red y lo mete en 'rbio'. Bytes metidos (> 0), 0 si el servidor cerro,
 * o ML_IO_ERROR / ML_IO_TIMEOUT. */
static int PumpIn(ML_TlsSession *s)
{
	int n = s->raw->recv(s->raw->ctx, s->pump, ML_TLS_PUMP);

	if (n <= 0)
		return n;
	if (BIO_write(s->rbio, s->pump, n) != n)
		return ML_IO_ERROR;
	return n;
}

/* ---- Cifrado de lo que ve ML_HttpExchange ---------------------------------------------------- */

static int TlsSend(void *ctx, const void *data, int len)
{
	ML_TlsSession *s = (ML_TlsSession *)ctx;
	const unsigned char *p = (const unsigned char *)data;
	int left = len;

	while (left > 0) {
		int r, err, out;

		ERR_clear_error();
		r = SSL_write(s->ssl, p, left);
		out = PumpOut(s);
		if (r > 0) {
			if (out != 0)
				return out;
			p += r;
			left -= r;
			continue;
		}
		err = SSL_get_error(s->ssl, r);
		if (err == SSL_ERROR_WANT_WRITE)
			continue;
		if (err == SSL_ERROR_WANT_READ) {            /* p. ej. una renegociacion */
			int in = PumpIn(s);

			if (in <= 0)
				return in == 0 ? ML_IO_ERROR : in;
			continue;
		}
		s->sslError = ERR_get_error();
		return ML_IO_ERROR;
	}
	return len;
}

static int TlsRecv(void *ctx, void *buf, int max)
{
	ML_TlsSession *s = (ML_TlsSession *)ctx;

	for (;;) {
		int r, err, out;

		ERR_clear_error();
		r = SSL_read(s->ssl, buf, max);
		out = PumpOut(s);                    /* por si AmiSSL tiene algo que mandar (alerta, KeyUpdate) */
		if (r > 0)
			return r;
		if (out != 0)
			return out;
		err = SSL_get_error(s->ssl, r);
		if (err == SSL_ERROR_ZERO_RETURN)
			return 0;                        /* close_notify: fin de la conexion */
		if (err == SSL_ERROR_WANT_WRITE)
			continue;
		if (err == SSL_ERROR_WANT_READ) {
			int in = PumpIn(s);

			if (in < 0)
				return in;
			if (in == 0)
				return 0;                    /* cerro sin close_notify: fin (T7) */
			continue;
		}
		s->sslError = ERR_get_error();
		return ML_IO_ERROR;
	}
}

/* ---- Apertura ------------------------------------------------------------------------------ */

/* Libera lo que haya. SSL_free tambien libera los BIO que se le dieron con SSL_set_bio. */
static void Release(ML_TlsSession *s, int biosGiven)
{
	if (s->ssl != NULL)
		SSL_free(s->ssl);
	if (!biosGiven) {                        /* aun no eran de la sesion: se liberan aparte */
		if (s->rbio != NULL) BIO_free(s->rbio);
		if (s->wbio != NULL) BIO_free(s->wbio);
	}
	if (s->ctx != NULL)
		SSL_CTX_free(s->ctx);
	s->ssl = NULL;
	s->ctx = NULL;
	s->rbio = NULL;
	s->wbio = NULL;
	s->open = 0;
}

/* Carga el certificado y la clave de cliente (PEM en memoria) en el contexto. */
static int LoadIdentity(SSL_CTX *ctx, const ML_TlsConfig *cfg)
{
	BIO *b;
	X509 *x = NULL;
	EVP_PKEY *k = NULL;
	int ok;

	if (cfg->clientCertPem == NULL)
		return 0;                            /* sin identidad: el servidor decidira */
	if (cfg->clientCertLen <= 0 || cfg->clientKeyPem == NULL || cfg->clientKeyLen <= 0)
		return ML_TLS_E_IDENTITY;

	b = BIO_new_mem_buf(cfg->clientCertPem, cfg->clientCertLen);
	if (b != NULL) {
		x = PEM_read_bio_X509(b, NULL, NULL, NULL);
		BIO_free(b);
	}
	b = BIO_new_mem_buf(cfg->clientKeyPem, cfg->clientKeyLen);
	if (b != NULL) {
		k = PEM_read_bio_PrivateKey(b, NULL, NULL, NULL);
		BIO_free(b);
	}
	ok = x != NULL && k != NULL &&
	     SSL_CTX_use_certificate(ctx, x) == 1 &&
	     SSL_CTX_use_PrivateKey(ctx, k) == 1 &&
	     SSL_CTX_check_private_key(ctx) == 1;
	if (x != NULL) X509_free(x);             /* el contexto guarda su propia referencia */
	if (k != NULL) EVP_PKEY_free(k);
	return ok ? 0 : ML_TLS_E_IDENTITY;
}

/* El certificado que presenta el servidor tiene que ser el guardado (T2). */
static int CheckPinned(SSL *ssl, const ML_TlsConfig *cfg)
{
	X509 *peer, *pinned = NULL;
	BIO *b;
	int rc;

	peer = SSL_get1_peer_certificate(ssl);
	if (peer == NULL)
		return ML_TLS_E_PIN;
	b = BIO_new_mem_buf(cfg->serverCertPem, cfg->serverCertLen);
	if (b != NULL) {
		pinned = PEM_read_bio_X509(b, NULL, NULL, NULL);
		BIO_free(b);
	}
	if (pinned == NULL) {
		X509_free(peer);
		return ML_TLS_E_NOSERVERCERT;
	}
	rc = X509_cmp(peer, pinned) == 0 ? 0 : ML_TLS_E_PIN;
	X509_free(peer);
	X509_free(pinned);
	return rc;
}

int ML_TlsOpen(ML_TlsSession *s, const ML_NetIo *raw, const ML_TlsConfig *cfg)
{
	int rc, biosGiven = 0;

	if (s == NULL)
		return ML_TLS_E_ARGS;
	memset(s, 0, sizeof(*s));
	if (raw == NULL || raw->send == NULL || raw->recv == NULL || cfg == NULL)
		return ML_TLS_E_ARGS;
	if (cfg->serverCertPem == NULL || cfg->serverCertLen <= 0)
		return ML_TLS_E_NOSERVERCERT;        /* sin certificado fijado no se conecta (T3) */

	s->raw = raw;
	s->io.ctx = s;
	s->io.send = TlsSend;
	s->io.recv = TlsRecv;

	ERR_clear_error();
	s->ctx = SSL_CTX_new(TLS_client_method());
	if (s->ctx == NULL)
		return ML_TLS_E_CRYPTO;
	if (SSL_CTX_ctrl(s->ctx, ML_SSL_CTRL_SET_MIN_PROTO_VERSION, ML_TLS1_2_VERSION, NULL) != 1) {
		Release(s, 0);
		return ML_TLS_E_CRYPTO;
	}
	rc = LoadIdentity(s->ctx, cfg);
	if (rc != 0) {
		Release(s, 0);
		return rc;
	}

	s->ssl = SSL_new(s->ctx);
	s->rbio = BIO_new(BIO_s_mem());
	s->wbio = BIO_new(BIO_s_mem());
	if (s->ssl == NULL || s->rbio == NULL || s->wbio == NULL) {
		Release(s, 0);
		return ML_TLS_E_CRYPTO;
	}
	SSL_set_bio(s->ssl, s->rbio, s->wbio);   /* desde aqui SSL_free libera los dos BIO */
	biosGiven = 1;
	SSL_set_connect_state(s->ssl);

	for (;;) {
		int r, err, out;

		ERR_clear_error();
		r = SSL_do_handshake(s->ssl);
		err = (r == 1) ? SSL_ERROR_NONE : SSL_get_error(s->ssl, r);
		out = PumpOut(s);                    /* tambien tras acabar: sale el Finished del cliente */
		if (r == 1) {
			if (out != 0) {
				Release(s, biosGiven);
				return IoToHttp(out, 1);
			}
			break;
		}
		if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
			if (out != 0) {
				Release(s, biosGiven);
				return IoToHttp(out, 1);
			}
			if (err == SSL_ERROR_WANT_READ) {
				int in = PumpIn(s);

				if (in == 0) {               /* el servidor cerro a mitad del apreton */
					Release(s, biosGiven);
					return ML_TLS_E_HANDSHAKE;
				}
				if (in < 0) {
					Release(s, biosGiven);
					return IoToHttp(in, 0);
				}
			}
			continue;
		}
		s->sslError = ERR_get_error();       /* error de verdad: la alerta ya se intento mandar */
		Release(s, biosGiven);
		return ML_TLS_E_HANDSHAKE;
	}

	rc = CheckPinned(s->ssl, cfg);
	if (rc != 0) {
		Release(s, biosGiven);
		return rc;
	}
	s->open = 1;
	return 0;
}

const ML_NetIo *ML_TlsIo(ML_TlsSession *s)
{
	return &s->io;
}

void ML_TlsClose(ML_TlsSession *s)
{
	if (s == NULL)
		return;
	if (s->open && s->ssl != NULL) {
		ERR_clear_error();
		SSL_shutdown(s->ssl);                /* pone close_notify en wbio; no se espera la del servidor */
		PumpOut(s);
	}
	Release(s, 1);
}
