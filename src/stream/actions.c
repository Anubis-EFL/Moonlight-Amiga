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
 * actions.c - PAIR, UNPAIR, LIST y QUIT (paso M1). Ver actions.h.
 *
 * El codigo es el de MLPair (tools/mlpair/mlpair.c), MLApps y MLLaunch CANCEL, que ya estan probados en el Amiga, con
 * dos cambios: la salida de texto sale por Say() y la capa de red se inicia con initializePlatform() (que ya abre los
 * hilos, AmiSSL y los sockets), igual que session.c.
 */
#include <exec/types.h>
#include <dos/dos.h>
#include <proto/exec.h>

#include <stdarg.h>
#include "mlloc.h"   /* 0.1.245: los textos de las acciones en el idioma del usuario */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "Limelight.h"
#include "Platform.h"
#include "../net/mlhttp.h"
#include "../net/serverinfo.h"
#include "../net/serverinfo_tls.h"
#include "../net/applist_tls.h"
#include "../net/appasset.h"
#include "../art/artpath.h"
#include "../art/art_file.h"
#include "../pair/mlserverkey.h"
#include "../net/launch.h"
#include "../net/launch_tls.h"
#include "../net/pairhttp.h"
#include "../net/mlsockio.h"
#include "../net/pairhttps.h"
#include "../pair/mlhex.h"
#include "../pair/mlpki.h"
#include "../pair/mlpair.h"
#include "session.h"
#include "actions.h"

#define INFO_SIZE          16384
#define DEFAULT_HTTPS_PORT 47984
#define DEFAULT_PORT       47989
#define DEFAULT_WAIT_SEC   120
#define CANCEL_TIMEOUT_MS  15000
#define ART_TIMEOUT_MS     10000
#define ART_BUF_SIZE       (2UL * 1024UL * 1024UL) /* el PNG recibido */
#define ART_MAX_APPS       64

static struct ML_ActionParams *P;   /* los parametros de la accion en marcha */

static char          InfoBuf[INFO_SIZE];
static ML_PairWork   Work;
static ML_PairResult Result;
static ML_Identity   Id;
static ML_TlsSession Tls;
static char          ServerPem[ML_PEM_MAX];

/* ---- salida ------------------------------------------------------------------------------------ */

static void Say(const char *format, ...)
{
	char line[256];
	va_list ap;
	int n;

	va_start(ap, format);
	vsnprintf(line, sizeof(line), format, ap);
	va_end(ap);
	n = (int)strlen(line);
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r'))
		line[--n] = 0;
	P->Say(line, P->SayUser);
}

/* Un error de red o de TLS: texto, codigo y, si lo hay, el error de AmiSSL que lo causo. */
static void PrintNetError(const char *what, int rc)
{
	Say(MLLoc_Str(MSG_ACT_NETERR), P->Name, what, ML_TlsErrorText(rc), (long)rc);
	if (Tls.sslError != 0)
		Say("  AmiSSL: error %08lx", (unsigned long)Tls.sslError);
}

/* Version mayor de "7.1.431.-1" -> 7. 0 si no empieza por cifras. */
static int MajorOf(const char *v)
{
	int n = 0;

	while (*v >= '0' && *v <= '9') {
		n = n * 10 + (*v - '0');
		v++;
	}
	return n;
}

/* ---- preparacion comun ------------------------------------------------------------------------- */

static unsigned short HttpPort(void)
{
	return P->Port != 0 ? P->Port : (unsigned short)DEFAULT_PORT;
}

static void FillTls(ML_TlsConfig *tc, const char *serverPem, int serverLen)
{
	tc->clientCertPem = Id.certPem;
	tc->clientCertLen = Id.certLen;
	tc->clientKeyPem = Id.keyPem;
	tc->clientKeyLen = Id.keyLen;
	tc->serverCertPem = serverPem;
	tc->serverCertLen = serverLen;
}

/* /serverinfo por HTTPS con nuestra identidad, reconociendo al servidor por serverPem. */
static int GetInfoTls(int httpsPort, const char *serverPem, int serverLen, ML_ServerInfo *si)
{
	ML_TlsConfig tc;
	int rc;

	FillTls(&tc, serverPem, serverLen);
	rc = ML_ServerInfoGetTls(P->Host, (unsigned short)httpsPort, 10000, si, InfoBuf, INFO_SIZE, &Tls, &tc);
	if (rc != 0)
		PrintNetError("serverinfo (HTTPS)", rc);
	return rc;
}

/* El servidor por HTTP: version y puerto HTTPS. 0 si bien. */
static int GetInfoHttp(ML_ServerInfo *si, int *httpsPort)
{
	int rc;

	Say("%s: servidor %s:%ld", P->Name, P->Host, (long)HttpPort());
	rc = ML_ServerInfoGet(P->Host, HttpPort(), 5000, si, InfoBuf, INFO_SIZE);
	if (rc != 0) {
		PrintNetError("serverinfo", rc);
		return rc;
	}
	*httpsPort = si->httpsPort > 0 ? (int)si->httpsPort : DEFAULT_HTTPS_PORT;
	Say("  appversion %s (mayor %ld), HttpsPort %ld, PairStatus por HTTP %ld", si->appVersion, (long)MajorOf(si->appVersion),
	    (long)*httpsPort, (long)si->pairStatus);
	return 0;
}

/*
 * Para LIST y QUIT: red iniciada, identidad y server.pem cargados, servidor consultado. Devuelve 0, o el codigo de
 * retorno con el motivo ya escrito. *serverLen es el de server.pem.
 */
static long PrepareEmparejado(int *httpsPort, int *serverLen)
{
	ML_ServerInfo si;

	if (ML_IdentityLoad(&Id, P->KeyDir) != 0 || Id.certLen <= 0) {
		Say(MLLoc_Str(MSG_ACT_NOID_PAIRFIRST), P->Name, P->KeyDir, P->Host);
		return ML_STREAM_BAD;
	}
	*serverLen = ML_IdentityLoadServerCertFor(ServerPem, (int)sizeof(ServerPem), P->KeyDir, P->Host, P->Port, NULL);
	if (*serverLen <= 0) {
		Say(MLLoc_Str(MSG_ACT_NOCERT_PAIRFIRST), P->Name, P->Host, P->KeyDir,
		    P->Host);
		return ML_STREAM_BAD;
	}
	if (GetInfoHttp(&si, httpsPort) != 0)
		return ML_STREAM_WARN;
	return 0;
}

/* Inicia la capa (hilos, AmiSSL, sockets). 0 si bien. */
static long BeginNet(void)
{
	int rc = initializePlatform();

	if (rc != 0) {
		Say(MLLoc_Str(MSG_ACT_NETINIT_FAIL), P->Name,
		    (long)rc);
		return ML_STREAM_FAIL;
	}
	return 0;
}

/* ---- LIST -------------------------------------------------------------------------------------- */

long ML_ActionList(struct ML_ActionParams *params)
{
	ML_TlsConfig tc;
	ML_App localApps[32];
	ML_App *apps;
	int max, httpsPort = DEFAULT_HTTPS_PORT, serverLen = 0, n, total = 0, i;
	long ret;

	P = params;
	if ((ret = BeginNet()) != 0)
		return ret;
	if ((ret = PrepareEmparejado(&httpsPort, &serverLen)) != 0)
		goto out;
	apps = P->Apps != NULL ? P->Apps : localApps;
	max = P->Apps != NULL ? P->MaxApps : (int)(sizeof(localApps) / sizeof(localApps[0]));
	FillTls(&tc, ServerPem, serverLen);
	n = ML_AppListGetTls(P->Host, (unsigned short)httpsPort, 10000, apps, max, &total, InfoBuf, INFO_SIZE, &Tls, &tc);
	if (n < 0) {
		PrintNetError("applist (HTTPS)", n);
		ret = ML_STREAM_WARN;
		goto out;
	}
	P->AppCount = n;
	if (P->Show || P->Apps == NULL) {
		Say(MLLoc_Str(MSG_ACT_APPS_HEADER), P->Name, (long)total, P->Host);
		for (i = 0; i < n; i++)
			Say(MLLoc_Str(MSG_ACT_APPS_BADID), apps[i].title, apps[i].idOk ? "" : MLLoc_Str(MSG_ACT_APPS_BADID_NOTE), apps[i].idText);
		if (total > n)
			Say(MLLoc_Str(MSG_ACT_APPS_ONLYSHOWN), (long)n, (long)total);
	}
	ret = ML_STREAM_OK;
out:
	cleanupPlatform();
	return ret;
}

/* ---- ART (miniaturas) -------------------------------------------------------------------------- */

long ML_ActionArt(struct ML_ActionParams *params, struct ML_ArtOptions *opt)
{
	ML_TlsConfig tc;
	char key[ML_SERVERKEY_MAX + 1], dir[256], path[300];
	char *png = NULL;
	ML_App *ArtApps = NULL; /* en el monton (antes estatica de 8 KB: ART veia titulos vacios e id 0, art.log 0.1.131) */
	int httpsPort = DEFAULT_HTTPS_PORT, serverLen = 0, n, total = 0, i, pngLen, httpSt = 0, rc;
	long ret;

	P = params;
	opt->Made = opt->Skipped = opt->Failed = 0;
	if (opt->ArtDir == NULL || opt->ArtDir[0] == 0) {
		Say(MLLoc_Str(MSG_ACT_ART_NODIR), P->Name);
		return ML_STREAM_BAD;
	}
	if (ML_ServerKey(P->Host, P->Port, key, (int)sizeof(key)) < 0 ||
	    ML_ArtServerDir(opt->ArtDir, key, dir, (int)sizeof(dir)) < 0) {
		Say(MLLoc_Str(MSG_ACT_ART_BADDIR), P->Name, P->Host);
		return ML_STREAM_BAD;
	}
	if ((ret = BeginNet()) != 0)
		return ret;
	if ((ret = PrepareEmparejado(&httpsPort, &serverLen)) != 0)
		goto out;
	FillTls(&tc, ServerPem, serverLen);
	ArtApps = (ML_App *)ML_ArtAlloc((unsigned long)ART_MAX_APPS * (unsigned long)sizeof(ML_App));
	if (ArtApps == NULL) {
		Say(MLLoc_Str(MSG_ACT_ART_NOMEM_LIST), P->Name);
		ret = ML_STREAM_FAIL;
		goto out;
	}
	n = ML_AppListGetTls(P->Host, (unsigned short)httpsPort, 10000, ArtApps, ART_MAX_APPS, &total, InfoBuf, INFO_SIZE, &Tls, &tc);
	if (n < 0) {
		PrintNetError("applist (HTTPS)", n);
		ret = ML_STREAM_WARN;
		goto out;
	}
	for (i = 0; i < n; i++)
		Say("  lista: \"%s\" id %s (%s)", ArtApps[i].title, ArtApps[i].idText, ArtApps[i].idOk ? "valido" : "NO valido");
	png = (char *)ML_ArtAlloc(ART_BUF_SIZE);
	if (png == NULL) {
		Say(MLLoc_Str(MSG_ACT_ART_NOMEM_COVER), P->Name, (long)(ART_BUF_SIZE / 1024UL));
		ret = ML_STREAM_FAIL;
		goto out;
	}
	if (ML_ArtEnsureDir(dir) != 0) {
		Say(MLLoc_Str(MSG_ACT_ART_MKDIR_FAIL), P->Name, dir);
		ret = ML_STREAM_FAIL;
		goto out;
	}
	for (i = 0; i < n; i++) {
		const ML_App *a = &ArtApps[i];

		if (!a->idOk || (opt->HasOnly && a->id != opt->OnlyAppId))
			continue;
		if (ML_ArtPath(opt->ArtDir, key, a->id, path, (int)sizeof(path)) < 0)
			continue;
		if (!opt->Force && ML_ArtPngOk(path)) {
			opt->Skipped++;
			continue;
		}
		Say(MLLoc_Str(MSG_ACT_ART_ONE), P->Name, a->title, a->idText);
		rc = ML_AppAssetGetTls(P->Host, (unsigned short)httpsPort, ART_TIMEOUT_MS, a->id, png, (int)ART_BUF_SIZE, &pngLen, &httpSt, &Tls, &tc);
		if (rc != 0) {
			if (rc == ML_ASSET_E_STATUS)
				Say(MLLoc_Str(MSG_ACT_ART_NOTGIVEN), (long)httpSt);   /* 0.1.250: el codigo que dio el servidor */
			else if (rc == ML_ASSET_E_NOTPNG)
				Say(MLLoc_Str(MSG_ACT_ART_NOTPNG));
			else
				PrintNetError("appasset (HTTPS)", rc);
			opt->Failed++;
			continue;
		}
		{
			struct ML_PngInfo pi;

			if (ML_PngInfoGet((const unsigned char *)png, (unsigned long)pngLen, &pi) == 0)
				Say("  PNG %ldx%ld, %ld bits, tipo %ld, entrelazado %ld, %s", (long)pi.Width, (long)pi.Height, (long)pi.BitDepth,
				    (long)pi.ColorType, (long)pi.Interlace, pi.Complete ? "completo" : "INCOMPLETO");
			else
				Say("  la cabecera IHDR del PNG no es valida");
		}
		rc = ML_ArtSavePng(path, png, (unsigned long)pngLen);
		if (rc != 0) {
			Say(MLLoc_Str(MSG_ACT_ART_SAVE_FAIL), path);
			opt->Failed++;
			continue;
		}
		Say("  PNG de %ld bytes guardado", (long)pngLen);
		opt->Made++;
	}
	if (total > n)
		Say(MLLoc_Str(MSG_ACT_ART_ONLYSEEN), (long)n, (long)total);
	Say(MLLoc_Str(MSG_ACT_ART_SUMMARY), P->Name, (long)opt->Made, (long)opt->Skipped, (long)opt->Failed);
	ret = opt->Failed > 0 && opt->Made == 0 && opt->Skipped == 0 ? ML_STREAM_WARN : ML_STREAM_OK;
out:
	ML_ArtFree(png);
	ML_ArtFree(ArtApps);
	cleanupPlatform();
	return ret;
}

/* ---- QUIT -------------------------------------------------------------------------------------- */

long ML_ActionQuit(struct ML_ActionParams *params)
{
	ML_TlsConfig tc;
	ML_LaunchResult lr;
	int httpsPort = DEFAULT_HTTPS_PORT, serverLen = 0, rc;
	long ret;

	P = params;
	if ((ret = BeginNet()) != 0)
		return ret;
	if ((ret = PrepareEmparejado(&httpsPort, &serverLen)) != 0)
		goto out;
	FillTls(&tc, ServerPem, serverLen);
	memset(&lr, 0, sizeof(lr));
	rc = ML_CancelGetTls(P->Host, (unsigned short)httpsPort, CANCEL_TIMEOUT_MS, &lr, InfoBuf, INFO_SIZE, &Tls, &tc);
	if (rc < 0) {
		PrintNetError("cancel (HTTPS)", rc);
		if (rc == -21 && lr.statusMessage[0] != 0)
			Say(MLLoc_Str(MSG_ACT_SERVER_SAYS), lr.statusMessage);
		ret = ML_STREAM_WARN;
		goto out;
	}
	Say(MLLoc_Str(MSG_ACT_APP_CLOSED), P->Name);
	ret = ML_STREAM_OK;
out:
	cleanupPlatform();
	return ret;
}

/* ---- PAIR y UNPAIR ----------------------------------------------------------------------------- */

static void PairProgress(void *ctx, int step, const char *text)
{
	(void)ctx;
	Say("  [paso %ld] %s", (long)step, text);
}

/* Carga la identidad, o la genera y la guarda (solo si create). 0 si hay una usable. */
static int GetIdentity(int create)
{
	int rc = ML_IdentityLoad(&Id, P->KeyDir);

	if (rc == ML_PKI_E_IO && create) {
		unsigned long long t0 = PltGetMillis();

		Say(MLLoc_Str(MSG_ACT_GENERATING), P->Name);
		rc = ML_IdentityGenerate(&Id);
		if (rc == 0) {
			Say("  generada en %ld ms", (long)(PltGetMillis() - t0));
			rc = ML_IdentitySave(&Id, P->KeyDir);
			if (rc != 0)
				Say(MLLoc_Str(MSG_ACT_ID_SAVE_WARN), P->KeyDir, ML_PkiErrorText(rc));
		}
	}
	if (rc != 0 && Id.certLen <= 0) {
		if (rc != ML_PKI_E_IO)
			Say(MLLoc_Str(MSG_ACT_ID_ERR), P->Name, ML_PkiErrorText(rc));
		return rc != 0 ? rc : -1;
	}
	return 0;
}

static void PrepareTransports(ML_PairConfig *cfg, ML_PairHttp *http, ML_PairHttps *https, int httpsPort,
                              const ML_ServerInfo *si)
{
	memset(cfg, 0, sizeof(*cfg));
	http->host = P->Host;
	http->port = HttpPort();
	http->req = Work.req;
	http->reqSize = (int)sizeof(Work.req);
	cfg->get = ML_PairHttpGet;
	cfg->getCtx = http;
	cfg->serverMajor = MajorOf(si->appVersion);
	cfg->timeoutMs = 10000;
	cfg->progress = PairProgress;

	https->host = P->Host;
	https->port = (unsigned short)httpsPort;
	https->req = Work.req;
	https->reqSize = (int)sizeof(Work.req);
	https->sess = &Tls;
	https->id = &Id;
	cfg->getSecure = ML_PairHttpsGet;
	cfg->getSecureCtx = https;
}

long ML_ActionUnpair(struct ML_ActionParams *params)
{
	ML_ServerInfo si;
	ML_PairConfig cfg;
	ML_PairHttp http;
	ML_PairHttps https;
	int rc, httpsPort = DEFAULT_HTTPS_PORT, serverLen;
	long ret;

	P = params;
	if ((ret = BeginNet()) != 0)
		return ret;
	if (GetInfoHttp(&si, &httpsPort) != 0) {
		ret = ML_STREAM_WARN;
		goto out;
	}
	if (GetIdentity(0) != 0) {
		Say(MLLoc_Str(MSG_ACT_UNPAIR_NOID), P->Name);
		ret = ML_STREAM_BAD;
		goto out;
	}
	PrepareTransports(&cfg, &http, &https, httpsPort, &si);
	serverLen = ML_IdentityLoadServerCertFor(ServerPem, (int)sizeof(ServerPem), P->KeyDir, P->Host, P->Port, NULL);
	if (serverLen > 0) {
		cfg.unpairCert = ServerPem;
		cfg.unpairCertLen = serverLen;
	} else {
		Say(MLLoc_Str(MSG_ACT_UNPAIR_NOCERT), P->Name);
	}
	rc = ML_PairUnpair(&cfg, &Work, &Result);
	if (rc != 0) {
		Say(MLLoc_Str(MSG_ACT_UNPAIR_ERR), P->Name, ML_PairErrorText(rc));
		ret = ML_STREAM_WARN;
		goto out;
	}
	Say(MLLoc_Str(MSG_ACT_UNPAIR_SENT), P->Name, Result.unpairSecure ? MLLoc_Str(MSG_ACT_ANSWERED200) : MLLoc_Str(MSG_ACT_NOANSWER));
	if (serverLen > 0 && GetInfoTls(httpsPort, ServerPem, serverLen, &si) == 0) {
		if (si.pairStatus == 1)
			Say(MLLoc_Str(MSG_ACT_UNPAIR_STILL),
			    P->Name, si.appVersion);   /* 0.1.246: la version del servidor que dio el error */
		else
			Say(MLLoc_Str(MSG_ACT_UNPAIR_DONE), P->Name);
	}
	ret = ML_STREAM_OK;
out:
	cleanupPlatform();
	return ret;
}

/* 0.1.298: la espera del PIN en trozos (ML_SockIoSetWaitHook): da el contador a P->Poll y deja cancelar. */
static unsigned long long PairT0;
static int PairTotalSec;
static int PairCancelled;

static int pair_wait(void *user)
{
	char line[96];
	long el = (long)((PltGetMillis() - PairT0) / 1000);

	(void)user;
	if (P->Poll == NULL)
		return 0;
	if (el > PairTotalSec)
		el = PairTotalSec;
	snprintf(line, sizeof(line), MLLoc_Str(MSG_ACT_PIN_WAITING), el, (long)PairTotalSec);
	if (P->Poll(line, P->PollUser) != 0) {
		PairCancelled = 1;
		return 1;
	}
	return 0;
}

long ML_ActionPair(struct ML_ActionParams *params)
{
	ML_ServerInfo si;
	ML_PairConfig cfg;
	ML_PairHttp http;
	ML_PairHttps https;
	int rc, httpsPort = DEFAULT_HTTPS_PORT, serverLen, waitSec;
	long ret;

	P = params;
	waitSec = P->WaitSec > 0 ? P->WaitSec : DEFAULT_WAIT_SEC;
	if ((ret = BeginNet()) != 0)
		return ret;
	if (GetInfoHttp(&si, &httpsPort) != 0) {
		ret = ML_STREAM_WARN;
		goto out;
	}
	if (GetIdentity(1) != 0) {
		ret = ML_STREAM_FAIL;
		goto out;
	}
	Say("%s: identidad en %s (certificado %ld bytes)", P->Name, P->KeyDir, (long)Id.certLen);
	PrepareTransports(&cfg, &http, &https, httpsPort, &si);
	cfg.pinTimeoutMs = waitSec * 1000;

	/* si ya hay certificado del servidor, se mira por HTTPS si ya estamos emparejados */
	serverLen = ML_IdentityLoadServerCertFor(ServerPem, (int)sizeof(ServerPem), P->KeyDir, P->Host, P->Port, NULL);
	if (serverLen > 0) {
		Say(MLLoc_Str(MSG_ACT_PAIR_CHECKING), P->Name);
		if (GetInfoTls(httpsPort, ServerPem, serverLen, &si) == 0 && si.pairStatus == 1) {
			Say(MLLoc_Str(MSG_ACT_PAIR_ALREADY), P->Name, P->Host);
			ret = ML_STREAM_OK;
			goto out;
		}
		Say(MLLoc_Str(MSG_ACT_PAIR_AGAIN));
	}

	/* el PIN: el que se da, o cuatro cifras al azar */
	if (P->Pin != NULL && P->Pin[0] != 0) {
		int i;

		if (strlen(P->Pin) != 4) {
			Say(MLLoc_Str(MSG_ACT_PIN_FOURDIGITS), P->Name);
			ret = ML_STREAM_BAD;
			goto out;
		}
		for (i = 0; i < 4; i++)
			if (P->Pin[i] < '0' || P->Pin[i] > '9') {
				Say(MLLoc_Str(MSG_ACT_PIN_FOURDIGITS), P->Name);
				ret = ML_STREAM_BAD;
				goto out;
			}
		strcpy(cfg.pin, P->Pin);
	} else {
		unsigned char r[4];
		int i;

		ML_Random(r, 4);
		for (i = 0; i < 4; i++)
			cfg.pin[i] = (char)('0' + (r[i] % 10));
		cfg.pin[4] = 0;
	}
	Say(MLLoc_Str(MSG_ACT_PIN_SHOW), P->Name, cfg.pin);
	Say(MLLoc_Str(MSG_ACT_PIN_TYPEIT), P->Name, P->Host, (long)waitSec);
	if (P->Notice != NULL) {
		char note[160];

		snprintf(note, sizeof(note), MLLoc_Str(MSG_ACT_PIN_NOTICE), cfg.pin, P->Host);
		P->Notice(note, P->NoticeUser);
	}

	PairCancelled = 0;
	PairTotalSec = waitSec;
	PairT0 = PltGetMillis();
	if (P->Poll != NULL)
		ML_SockIoSetWaitHook(pair_wait, NULL);
	rc = ML_PairRun(&Id, &cfg, &Work, &Result);
	ML_SockIoSetWaitHook(NULL, NULL);
	if (P->Notice != NULL)
		P->Notice("", P->NoticeUser);
	if (rc != 0 && PairCancelled) {
		Say(MLLoc_Str(MSG_ACT_PAIR_CANCELLED), P->Name);
		ret = ML_STREAM_WARN;
		goto out;
	}
	if (rc != 0) {
		Say(MLLoc_Str(MSG_ACT_PAIR_FAIL), P->Name, (long)Result.step, ML_PairErrorText(rc));
		if (rc == ML_PAIR_E_NET || rc == ML_PAIR_E_TLS)
			PrintNetError("red", Result.netError);
		if (rc == ML_PAIR_E_HTTP)
			Say("  HTTP %ld", (long)Result.httpStatus);
		if (Result.pkiError != 0)
			Say("  AmiSSL: %s", ML_PkiErrorText(Result.pkiError));
		if (rc == ML_PAIR_E_BUSY)
			Say(MLLoc_Str(MSG_ACT_PAIR_BUSY));
		if (rc == ML_PAIR_E_REFUSED && Result.step == 1)
			Say(MLLoc_Str(MSG_ACT_PAIR_REFUSED1));
		if (rc == ML_PAIR_E_REFUSED && Result.step >= 3 && Result.step <= 4)
			Say(MLLoc_Str(MSG_ACT_PAIR_WRONGPIN));
		if (rc == ML_PAIR_E_NET && Result.step == 1 && Result.netError == ML_HTTP_ERR_CLOSED)
			Say(MLLoc_Str(MSG_ACT_PAIR_CLOSED));
		if (Result.unpairSent)
			Say(MLLoc_Str(MSG_ACT_PAIR_UNPAIRSENT), Result.unpairSecure ? MLLoc_Str(MSG_ACT_ANSWERED200) : MLLoc_Str(MSG_ACT_NOANSWER));
		ret = ML_STREAM_WARN;
		goto out;
	}
	Say(MLLoc_Str(MSG_ACT_PAIR_DONE), P->Name);

	rc = ML_IdentitySaveServerCertFor(Result.serverCert, Result.serverCertLen, P->KeyDir, P->Host, P->Port);
	if (rc != 0)
		Say(MLLoc_Str(MSG_ACT_CERT_SAVE_WARN), P->Name, ML_PkiErrorText(rc));
	else
		Say("  certificado del servidor guardado (%ld bytes)", (long)Result.serverCertLen);

	/* comprobar con el servidor, ya por HTTPS: PairStatus debe ser 1 */
	if (GetInfoTls(httpsPort, Result.serverCert, Result.serverCertLen, &si) == 0) {
		Say("  PairStatus ahora (HTTPS): %ld (1 = emparejado)", (long)si.pairStatus);
		if (si.pairStatus != 1) {
			Say(MLLoc_Str(MSG_ACT_NOT_PAIRED_WARN), P->Name);
			ret = ML_STREAM_WARN;
			goto out;
		}
	} else {
		ret = ML_STREAM_WARN;
		goto out;
	}
	ret = ML_STREAM_OK;
out:
	cleanupPlatform();
	return ret;
}

/* ---- PROBE ------------------------------------------------------------------------------------- */
/*
 * Estado de varios servidores de una vez (0.1.121): una sola vez la capa de red, uno a uno y en
 * silencio salvo la linea de avance por Say. Por cada servidor:
 *   1. /serverinfo por HTTP con plazo corto (1,5 s): contesta o no (Online).
 *   2. Si contesta y hay identidad y server.pem: /serverinfo por HTTPS con nuestra identidad y reconociendo al servidor por
 *      server.pem (3 s). Solo por HTTPS dice Sunshine si ESTE cliente esta emparejado (TLS.md T13). Si falla la conexion o
 *      el servidor no nos da por emparejados (incluido que server.pem sea de otro servidor): Paired = ML_PROBE_NO.
 *   3. Sin identidad o sin server.pem: Paired = ML_PROBE_NO sin pedir nada mas.
 */
long ML_ActionProbe(struct ML_ActionParams *params, struct ML_ServerProbe *probes, int count)
{
	ML_ServerInfo si;
	ML_TlsConfig tc;
	int haveKeys = 0, serverLen = 0, legacy = 0, i, rc;
	long ret;

	P = params;
	if ((ret = BeginNet()) != 0)
		return ret;
	haveKeys = ML_IdentityLoad(&Id, P->KeyDir) == 0 && Id.certLen > 0;
	for (i = 0; i < count; i++) {
		struct ML_ServerProbe *pr = &probes[i];
		unsigned short port = pr->Port != 0 ? pr->Port : (unsigned short)DEFAULT_PORT;

		pr->Online = 0;
		pr->Paired = ML_PROBE_UNKNOWN;
		pr->Game = 0;
		if (pr->Host == NULL || pr->Host[0] == 0)
			continue;
		Say(MLLoc_Str(MSG_ACT_PROBING), (long)(i + 1), (long)count);
		rc = ML_ServerInfoGet(pr->Host, port, 1500, &si, InfoBuf, INFO_SIZE);
		if (rc != 0)
			continue;
		pr->Online = 1;
		pr->Game = si.currentGame;
		/* el certificado de ESTE servidor (o el antiguo server.pem si aun no tiene el suyo) */
		serverLen = haveKeys ? ML_IdentityLoadServerCertFor(ServerPem, (int)sizeof(ServerPem), P->KeyDir, pr->Host, port, &legacy) : 0;
		if (serverLen <= 0) {
			pr->Paired = ML_PROBE_NO;
			continue;
		}
		FillTls(&tc, ServerPem, serverLen);
		rc = ML_ServerInfoGetTls(pr->Host, (unsigned short)(si.httpsPort > 0 ? si.httpsPort : DEFAULT_HTTPS_PORT), 3000, &si,
		                         InfoBuf, INFO_SIZE, &Tls, &tc);
		pr->Paired = (rc == 0 && si.pairStatus == 1) ? ML_PROBE_YES : ML_PROBE_NO;
		if (rc == 0)
			pr->Game = si.currentGame;
		/* migracion: el antiguo server.pem valio para este servidor: se copia a su propio fichero */
		if (legacy && pr->Paired == ML_PROBE_YES) {
			if (ML_IdentitySaveServerCertFor(ServerPem, serverLen, P->KeyDir, pr->Host, port) == 0)
				Say("%s: certificado de %s copiado a su propio fichero", P->Name, pr->Host);
		}
	}
	cleanupPlatform();
	return ML_STREAM_OK;
}
