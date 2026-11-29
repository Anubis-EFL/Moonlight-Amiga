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
 * rexx.c - el puerto ARexx (docs/AREXX.md). SIN COMPILAR NI PROBAR.
 *
 * Ordenes (el nombre se escribe en mayusculas o minusculas). Cada una da un solo dato en el RESULT (libro de ARexx, cap. 7), igual con
 * cualquier version de rexxsyslib.library; no hay STEM ni VAR (0.1.296):
 *   VERSION                      el numero de version
 *   STATE [MODE|SERVER|APP]      sin palabra, IDLE o STREAMING; MODE: WINDOW o FULLSCREEN; SERVER y APP: el nombre elegido
 *   LIST SERVERS|APPS [n]        sin numero, cuantos hay; con n (desde 1), el nombre; fuera de rango RC 5
 *   STATS [dato]                 sin palabra, los fps que se ven (SHOWN). Datos: WIDTH HEIGHT FPS (pedidos) RECV DECODED SHOWN (fps)
 *                                KBPS LOSS (%) HOST (ms del servidor) RTT (ms) CPU (libre, %): medias desde la llamada anterior; sin
 *                                sesion RC 5. Una cifra sin dato sale -1
 *   START [SERVER nombre] [APP nombre] [WIDTH n] [HEIGHT n] [FPS n] [DEPTH n] [WINDOW|FULLSCREEN]
 *                                conecta; contesta en cuanto acepta la orden (el resultado de la sesion no se espera). Lo que se
 *                                da vale desde ya y hasta que se cambie, como lo elegido en la zona de preferencias rapidas.
 *   STOP                         desconecta la sesion en marcha
 *   QUIT                         termina el programa (con sesion, la corta antes)
 * RC 0 bien; 5 la orden no se puede ahora (STOP sin sesion, START con una en marcha, nombre que no esta, n fuera de rango); 10 no se
 * entiende la orden; 20 sin memoria.
 */
#include <exec/types.h>
#include <exec/ports.h>
#include <exec/libraries.h>
#include <rexx/storage.h>
#include <rexx/rxslib.h>
#include <proto/exec.h>
#include <proto/rexxsyslib.h>
#include <string.h>
#include <stdio.h>

#include <moonlight/version.h>
#include "rexx.h"

struct RxsLib *RexxSysBase = NULL;

#define BASE_NAME "MOONLIGHT"
#define MAX_TOKENS 12
#define TOKEN_LEN 80
#define MAX_PORT_NUMBER 99

static struct MsgPort *Port = NULL;
static char PortName[40];
static char BaseName[32];

void MLRexx_SetName(const char *name)
{
	ULONG i = 0;

	BaseName[0] = 0;
	if (name == NULL)
		return;
	while (name[i] && i < sizeof(BaseName) - 1)
	{
		char c = name[i];

		BaseName[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c; /* los nombres de puerto de ARexx se escriben en mayusculas */
		i++;
	}
	BaseName[i] = 0;
}

BOOL MLRexx_Open(void)
{
	ULONG n;

	if (Port != NULL)
		return TRUE;
	RexxSysBase = (struct RxsLib *)OpenLibrary((CONST_STRPTR)RXSNAME, 0) /* RXSNAME: rexx/rxslib.h */;
	if (RexxSysBase == NULL)
		return FALSE;
	Port = CreateMsgPort();
	if (Port == NULL)
	{
		CloseLibrary((struct Library *)RexxSysBase);
		RexxSysBase = NULL;
		return FALSE;
	}
	Port->mp_Node.ln_Name = (char *)PortName;
	Port->mp_Node.ln_Pri = 0;
	Forbid(); /* buscar el nombre y anadir el puerto sin que nadie se cuele entre medias */
	if (BaseName[0])
	{
		strcpy(PortName, BaseName);
		if (FindPort((CONST_STRPTR)PortName) == NULL)
		{
			AddPort(Port);
			Permit();
			return TRUE;
		}
	}
	else
	{
		for (n = 1; n <= MAX_PORT_NUMBER; n++)
		{
			sprintf(PortName, "%s.%lu", BASE_NAME, (unsigned long)n);
			if (FindPort((CONST_STRPTR)PortName) == NULL)
			{
				AddPort(Port);
				Permit();
				return TRUE;
			}
		}
	}
	Permit();
	DeleteMsgPort(Port);
	Port = NULL;
	PortName[0] = 0;
	CloseLibrary((struct Library *)RexxSysBase);
	RexxSysBase = NULL;
	return FALSE;
}

static void reply(struct RexxMsg *m, LONG rc, const char *text)
{
	m->rm_Result1 = rc;
	m->rm_Result2 = 0;
	if (rc == 0 && text != NULL && (m->rm_Action & RXFF_RESULT))
	{
		UBYTE *arg = CreateArgstring((CONST_STRPTR)text, (ULONG)strlen(text));

		if (arg != NULL)
			m->rm_Result2 = (LONG)arg;
		else
			m->rm_Result1 = 20;
	}
	ReplyMsg((struct Message *)m);
}

void MLRexx_Close(void)
{
	struct Message *m;

	if (Port == NULL)
		return;
	RemPort(Port);
	while ((m = GetMsg(Port)) != NULL)
	{
		if (RexxSysBase != NULL && IsRexxMsg((struct RexxMsg *)m))
			reply((struct RexxMsg *)m, 10, NULL);
		else
			ReplyMsg(m);
	}
	DeleteMsgPort(Port);
	Port = NULL;
	PortName[0] = 0;
	if (RexxSysBase != NULL)
	{
		CloseLibrary((struct Library *)RexxSysBase);
		RexxSysBase = NULL;
	}
}

const char *MLRexx_PortName(void)
{
	return Port != NULL ? PortName : "";
}

ULONG MLRexx_SigMask(void)
{
	return Port != NULL ? (1UL << Port->mp_SigBit) : 0;
}

/* ---- Analisis de la orden ----------------------------------------------------------------------- */

static char Tok[MAX_TOKENS][TOKEN_LEN];

/* Parte @s en palabras (separadas por blancos; "entre comillas" una sola). Devuelve cuantas; -1 si no caben. */
static int tokenize(const char *s)
{
	int n = 0;

	for (;;)
	{
		ULONG len = 0;

		while (*s == ' ' || *s == '\t' || *s == '\n')
			s++;
		if (*s == 0)
			break;
		if (n >= MAX_TOKENS)
			return -1;
		if (*s == '"' || *s == '\'')
		{
			char q = *s++;

			while (*s && *s != q)
			{
				if (len < TOKEN_LEN - 1)
					Tok[n][len++] = *s;
				s++;
			}
			if (*s == q)
				s++;
		}
		else
			while (*s && *s != ' ' && *s != '\t' && *s != '\n')
			{
				if (len < TOKEN_LEN - 1)
					Tok[n][len++] = *s;
				s++;
			}
		Tok[n][len] = 0;
		n++;
	}
	return n;
}

static char Upper(char c)
{
	return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

/* Compara sin distinguir mayusculas (solo ASCII; las vocales acentuadas se comparan tal cual). */
static int same(const char *a, const char *b)
{
	while (*a && *b)
	{
		if (Upper(*a) != Upper(*b))
			return 0;
		a++;
		b++;
	}
	return *a == 0 && *b == 0;
}

/* El indice (0..count-1) del nombre @name entre los @count que da @get; -1 si no esta. Tambien vale el numero (desde 1). */
static LONG find_name(const char *name, ULONG count, const char *(*get)(ULONG))
{
	ULONG i, v = 0;
	int num = 1;

	for (i = 0; name[i]; i++)
	{
		if (name[i] < '0' || name[i] > '9' || i > 4)
		{
			num = 0;
			break;
		}
		v = v * 10 + (ULONG)(name[i] - '0');
	}
	for (i = 0; i < count; i++)
		if (get != NULL && same(name, get(i)))
			return (LONG)i;
	if (num && i > 0 && v >= 1 && v <= count)
		return (LONG)(v - 1);
	return -1;
}

/* ---- Variables del que llama ---------------------------------------------------------------------- */

/* ---- Las ordenes ---------------------------------------------------------------------------------- */

static void do_version(struct RexxMsg *m, int n)
{
	(void)n;
	reply(m, 0, ML_VERSION_STRING);
}

/* STATE [MODE|SERVER|APP]: sin palabra, IDLE o STREAMING. Cada orden da un solo dato en el RESULT (libro de ARexx, cap. 7). */
static void do_state(struct RexxMsg *m, int n, const struct MLRexxInfo *info)
{
	if (n < 2)
	{
		reply(m, 0, info->Streaming ? "STREAMING" : "IDLE");
		return;
	}
	if (same(Tok[1], "MODE"))
		reply(m, 0, info->Windowed ? "WINDOW" : "FULLSCREEN");
	else if (same(Tok[1], "SERVER"))
		reply(m, 0, (info->ServerSel < info->ServerCount && info->ServerName) ? info->ServerName(info->ServerSel) : "");
	else if (same(Tok[1], "APP"))
		reply(m, 0, (info->AppSel < info->AppCount && info->AppName) ? info->AppName(info->AppSel) : "");
	else
		reply(m, 10, NULL);
}

/* LIST SERVERS|APPS [n]: sin numero, cuantos hay; con n (desde 1), el nombre. Fuera de rango, RC 5. */
static void do_list(struct RexxMsg *m, int n, const struct MLRexxInfo *info)
{
	ULONG count, idx = 0;
	const char *(*get)(ULONG);
	char num[16];
	const char *p;

	if (n < 2)
	{
		reply(m, 10, NULL);
		return;
	}
	if (same(Tok[1], "SERVERS"))
	{
		count = info->ServerCount;
		get = info->ServerName;
	}
	else if (same(Tok[1], "APPS"))
	{
		count = info->AppCount;
		get = info->AppName;
	}
	else
	{
		reply(m, 10, NULL);
		return;
	}
	if (n < 3)
	{
		sprintf(num, "%lu", (unsigned long)count);
		reply(m, 0, num);
		return;
	}
	p = Tok[2];
	if (*p == 0)
	{
		reply(m, 10, NULL);
		return;
	}
	for (; *p; p++)
	{
		if (*p < '0' || *p > '9' || idx > 100000UL)
		{
			reply(m, 10, NULL); /* no es un numero */
			return;
		}
		idx = idx * 10UL + (ULONG)(*p - '0');
	}
	if (idx < 1 || idx > count || get == NULL)
	{
		reply(m, 5, NULL);
		return;
	}
	reply(m, 0, get(idx - 1));
}

/* 59,8 a partir de 598 (decimas). */
static void tenths(char *out, ULONG v)
{
	sprintf(out, "%lu.%lu", (unsigned long)(v / 10UL), (unsigned long)(v % 10UL));
}

/* STATS [dato]: sin palabra, los fps que se ven; con ella, ese dato. Sin sesion con video, RC 5. */
static void do_stats(struct RexxMsg *m, int n, const struct MLRexxInfo *info)
{
	struct MLRexxStats st;
	char b[24];

	if (!info->Streaming || info->Stats == NULL || !info->Stats(&st))
	{
		reply(m, 5, NULL);
		return;
	}
	if (n < 2 || same(Tok[1], "SHOWN"))
		tenths(b, st.Shown10);
	else if (same(Tok[1], "WIDTH"))
		sprintf(b, "%lu", (unsigned long)st.Width);
	else if (same(Tok[1], "HEIGHT"))
		sprintf(b, "%lu", (unsigned long)st.Height);
	else if (same(Tok[1], "FPS"))
		sprintf(b, "%lu", (unsigned long)st.Fps);
	else if (same(Tok[1], "RECV"))
		tenths(b, st.Recv10);
	else if (same(Tok[1], "DECODED"))
		tenths(b, st.Decoded10);
	else if (same(Tok[1], "KBPS"))
		sprintf(b, "%lu", (unsigned long)st.Kbps);
	else if (same(Tok[1], "LOSS"))
		tenths(b, st.Loss10);
	else if (same(Tok[1], "HOST"))
		tenths(b, st.Host10);
	else if (same(Tok[1], "RTT"))
		sprintf(b, "%ld", st.RttMs);
	else if (same(Tok[1], "CPU"))
		sprintf(b, "%ld", st.CpuFree);
	else
	{
		reply(m, 10, NULL);
		return;
	}
	reply(m, 0, b);
}

/* Contesta una orden. Devuelve 1 si la orden pide una accion (queda en @req). */
static int handle(struct RexxMsg *m, const struct MLRexxInfo *info, struct MLRexxReq *req)
{
	int n;

	if ((m->rm_Action & RXCODEMASK) != RXCOMM || m->rm_Args[0] == NULL) /* 0.1.278: con la mascara, como en la guia del programador (capitulo 7) */
	{
		reply(m, 10, NULL); /* una llamada a funcion, no una orden */
		return 0;
	}
	n = tokenize((const char *)m->rm_Args[0]);
	if (n < 1)
	{
		reply(m, 10, NULL);
		return 0;
	}
	if (same(Tok[0], "VERSION"))
		do_version(m, n);
	else if (same(Tok[0], "STATE"))
		do_state(m, n, info);
	else if (same(Tok[0], "LIST"))
		do_list(m, n, info);
	else if (same(Tok[0], "STATS"))
		do_stats(m, n, info);
	else if (same(Tok[0], "START"))
	{
		LONG srv = -1, app = -1, w = -1, h = -1, f = -1, d = -1, win = -1;
		int i = 1;

		if (info->Streaming || req->Kind != MLREXX_NONE)
		{
			reply(m, 5, NULL);
			return 0;
		}
		while (i < n)
		{
			if (same(Tok[i], "WINDOW") || same(Tok[i], "FULLSCREEN"))
			{
				win = same(Tok[i], "WINDOW") ? 1 : 0;
				i++;
				continue;
			}
			if (i + 1 >= n)
			{
				reply(m, 10, NULL); /* falta el valor */
				return 0;
			}
			if (same(Tok[i], "SERVER"))
			{
				srv = find_name(Tok[i + 1], info->ServerCount, info->ServerName);
				if (srv < 0)
				{
					reply(m, 5, NULL);
					return 0;
				}
			}
			else if (same(Tok[i], "APP"))
			{
				app = find_name(Tok[i + 1], info->AppCount, info->AppName);
				if (app < 0)
				{
					reply(m, 5, NULL);
					return 0;
				}
			}
			else if (same(Tok[i], "WIDTH") || same(Tok[i], "HEIGHT") || same(Tok[i], "FPS") || same(Tok[i], "DEPTH"))
			{
				LONG v = 0;
				ULONG k;

				for (k = 0; Tok[i + 1][k]; k++)
				{
					if (Tok[i + 1][k] < '0' || Tok[i + 1][k] > '9' || k > 5)
					{
						reply(m, 10, NULL);
						return 0;
					}
					v = v * 10 + (Tok[i + 1][k] - '0');
				}
				if (k == 0)
				{
					reply(m, 10, NULL);
					return 0;
				}
				if (same(Tok[i], "WIDTH"))
					w = v;
				else if (same(Tok[i], "HEIGHT"))
					h = v;
				else if (same(Tok[i], "FPS"))
					f = v;
				else
					d = v;
			}
			else
			{
				reply(m, 10, NULL);
				return 0;
			}
			i += 2;
		}
		req->Kind = MLREXX_START;
		req->Server = srv;
		req->App = app;
		req->Width = w;
		req->Height = h;
		req->Fps = f;
		req->Depth = d;
		req->Windowed = win;
		reply(m, 0, NULL);
		return 1;
	}
	else if (same(Tok[0], "STOP"))
	{
		if (!info->Streaming || req->Kind != MLREXX_NONE)
		{
			reply(m, 5, NULL);
			return 0;
		}
		req->Kind = MLREXX_STOP;
		reply(m, 0, NULL);
		return 1;
	}
	else if (same(Tok[0], "QUIT"))
	{
		if (req->Kind == MLREXX_QUIT)
		{
			reply(m, 0, NULL);
			return 0;
		}
		req->Kind = MLREXX_QUIT; /* QUIT pasa por delante de un START o un STOP pendiente */
		reply(m, 0, NULL);
		return 1;
	}
	else
		reply(m, 10, NULL);
	return 0;
}

void MLRexx_Service(const struct MLRexxInfo *info, struct MLRexxReq *req)
{
	struct Message *msg;

	req->Kind = MLREXX_NONE;
	req->Server = -1;
	req->App = -1;
	req->Width = req->Height = req->Fps = req->Depth = req->Windowed = -1;
	if (Port == NULL)
		return;
	while ((msg = GetMsg(Port)) != NULL)
	{
		if (!IsRexxMsg((struct RexxMsg *)msg))
		{
			ReplyMsg(msg);
			continue;
		}
		(void)handle((struct RexxMsg *)msg, info, req);
	}
}
