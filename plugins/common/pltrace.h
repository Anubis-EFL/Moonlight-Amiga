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
 * pltrace.h - traza de DIAGNOSTICO para los plugins de mandos (0.1.154). Solo la usan gip.mlplug y lowlevel.mlplug mientras se busca
 * el error de software (8000 000A / 8000 0004) que sale en la primera llamada a Poll desde Moonlight.
 *
 * Cada linea se escribe en el acto en un fichero propio del plugin: se abre (o se crea), se va al final, se escribe y se cierra
 * (como vc_say de videocodec.mlplug), asi la ultima linea del fichero es el ultimo paso que se llego a dar aunque el programa caiga
 * justo despues. Solo se llama desde la tarea que llama a Open y Poll (nunca desde el hook de Neptune). No usa libc.
 *
 * dos.library: se abre en cada linea (como vc_say). Los nombres ML_Dos* de videocodec/vc_calls.h no se comparten (cada plugin lleva
 * su cabecera); aqui van con el prefijo PLT_.
 *
 * Uso: en el .c del plugin,   static struct PltState plt;   y   plt_start(&plt, "gip", "PROGDIR:MLPlugGip.log", "T:MLPlugGip.log");
 *      PLT("texto");  PLT1("texto", a);  PLT2("texto", a, b);  PLT3(...);  PLT4(...)   escriben "NNNN [gip] texto a=$.. b=$.. ..".
 * Solo escriben si plt_on es distinto de 0 (el plugin lo pone y quita para acotar el volumen) y hasta PLT_MAX lineas.
 */
#ifndef ML_PLTRACE_H
#define ML_PLTRACE_H

#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/tasks.h>
#include <proto/exec.h>

#define PLT_MAX 6000UL

LONG PLT_DosOpen(__reg("a6") struct Library *b, __reg("d1") const char *name, __reg("d2") LONG mode) = "\tjsr\t-30(a6)";
LONG PLT_DosClose(__reg("a6") struct Library *b, __reg("d1") LONG fh) = "\tjsr\t-36(a6)";
LONG PLT_DosWrite(__reg("a6") struct Library *b, __reg("d1") LONG fh, __reg("d2") const void *buf,
                  __reg("d3") LONG len) = "\tjsr\t-48(a6)";
LONG PLT_DosSeek(__reg("a6") struct Library *b, __reg("d1") LONG fh, __reg("d2") LONG pos,
                 __reg("d3") LONG mode) = "\tjsr\t-66(a6)";
#define PLT_MODE_READWRITE 1004 /* MODE_READWRITE: abre, o crea si no existe */
#define PLT_MODE_NEWFILE 1006   /* MODE_NEWFILE: crea vacio */
#define PLT_OFFSET_END 1        /* OFFSET_END */

struct PltState
{
	const char *Tag;       /* "gip" o "lowlevel" */
	const char *Path;      /* el fichero elegido; NULL = sin traza */
	ULONG Seq;             /* lineas escritas */
};

static int plt_on;         /* 0 = callado */
/* 0.3.13: sin -DML_PLTRACE la traza vieja sigue apagada; el plugin gip puede pedir en tiempo de ejecucion SOLO sus lineas de paquetes
 * (MLGIPTRACE): plt_force = 1 antes de plt_start abre el fichero y plt_io = 1 (solo mientras escribe una de esas lineas) las deja pasar. */
static int plt_force;
static int plt_io;

static ULONG plt_text(char *line, ULONG n, ULONG max, const char *s)
{
	while (*s && n + 1 < max)
		line[n++] = *s++;
	return n;
}

static ULONG plt_dec(char *line, ULONG n, ULONG max, ULONG v)
{
	char digits[12];
	ULONG nd = 0;

	do
	{
		digits[nd++] = (char)('0' + v % 10);
		v /= 10;
	} while (v && nd < 11);
	while (nd && n + 1 < max)
		line[n++] = digits[--nd];
	return n;
}

static ULONG plt_hex(char *line, ULONG n, ULONG max, ULONG v)
{
	static const char hexd[] = "0123456789abcdef";
	int sh;

	if (n + 10 >= max)
		return n;
	line[n++] = '$';
	for (sh = 28; sh >= 0; sh -= 4)
		line[n++] = hexd[(v >> sh) & 15];
	return n;
}

/* Escribe @line (n bytes) al final del fichero de @st: abre, va al final, escribe y cierra (~60 ms por llamada en su Amiga). */
static void plt_write_raw(struct PltState *st, const char *line, ULONG n)
{
	struct Library *dos;
	LONG fh;

	dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	if (!dos)
		return;
	fh = PLT_DosOpen(dos, st->Path, PLT_MODE_READWRITE);
	if (fh)
	{
		PLT_DosSeek(dos, fh, 0, PLT_OFFSET_END);
		PLT_DosWrite(dos, fh, line, (LONG)n);
		PLT_DosClose(dos, fh);
	}
	CloseLibrary(dos);
}

/* 0.3.14: las lineas de paquetes de MLGIPTRACE (plt_io) se juntan en este buffer y se escriben de una vez al llenarse o al llamar a
 * plt_flush (el plugin lo hace al cerrar el ultimo mando). Una escritura por linea costaba ~60 ms y dos lineas por orden de vibracion
 * dejaban el juego muy lento y cambiaban el ritmo de las ordenes. Si el programa cae con un Guru, lo que quedara en el buffer se pierde. */
#define PLT_RAM 16384UL
static char plt_ram[PLT_RAM];
static ULONG plt_ramlen;

static void plt_flush(struct PltState *st)
{
	if (plt_ramlen && st->Path)
		plt_write_raw(st, plt_ram, plt_ramlen);
	plt_ramlen = 0;
}

static void plt_write(struct PltState *st, const char *line, ULONG n)
{
	if (plt_io && n <= PLT_RAM)
	{
		if (plt_ramlen + n > PLT_RAM)
			plt_flush(st);
		{
			ULONG i;

			for (i = 0; i < n; i++)
				plt_ram[plt_ramlen + i] = line[i];
		}
		plt_ramlen += n;
		return;
	}
	plt_flush(st);               /* una linea de la traza vieja: antes las que esperan, para que el orden se conserve */
	plt_write_raw(st, line, n);
}

/* Vacia el fichero (PROGDIR:, o @fallback si ahi no se puede escribir) y deja escrita la cabecera. */
static void plt_start(struct PltState *st, const char *tag, const char *path, const char *fallback)
{
	struct Library *dos;
	LONG fh;
	char line[100];
	ULONG n;

	st->Tag = tag;
	st->Path = 0;
	st->Seq = 0;
#ifndef ML_PLTRACE
	if (!plt_force)
		return;  /* 0.1.157: sin traza (Path NULL); cada linea costaba ~60 ms y dejaba sin servir la cola. Se activa con -DML_PLTRACE (o, 0.3.13, con plt_force) */
#endif
	dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	if (!dos)
		return;
	fh = PLT_DosOpen(dos, path, PLT_MODE_NEWFILE);
	if (fh)
		st->Path = path;
	else
	{
		fh = PLT_DosOpen(dos, fallback, PLT_MODE_NEWFILE);
		if (fh)
			st->Path = fallback;
	}
	if (fh)
		PLT_DosClose(dos, fh);
	CloseLibrary(dos);
	if (!st->Path)
		return;
	n = plt_text(line, 0, sizeof(line), "traza de ");
	n = plt_text(line, n, sizeof(line), tag);
	n = plt_text(line, n, sizeof(line), " nueva; plugin 0.1.157\n");
	plt_write(st, line, n);
}

/* n = cuantos de a..d se escriben. */
static void plt_log(struct PltState *st, const char *msg, ULONG n, ULONG a, ULONG b, ULONG c, ULONG d)
{
	char line[200];
	ULONG len = 0, i;
	ULONG v[4];

	if (!plt_on || !st->Path || st->Seq >= PLT_MAX)
		return;
#ifndef ML_PLTRACE
	if (!plt_io)
		return;
#endif
	st->Seq++;
	v[0] = a; v[1] = b; v[2] = c; v[3] = d;
	len = plt_dec(line, len, sizeof(line), st->Seq);
	len = plt_text(line, len, sizeof(line), " [");
	len = plt_text(line, len, sizeof(line), st->Tag);
	len = plt_text(line, len, sizeof(line), "] ");
	len = plt_text(line, len, sizeof(line), msg);
	for (i = 0; i < n && i < 4; i++)
	{
		line[len++] = ' ';
		line[len++] = (char)('a' + i);
		line[len++] = '=';
		len = plt_hex(line, len, sizeof(line) - 2, v[i]);
	}
	line[len++] = '\n';
	plt_write(st, line, len);
}

/* La tarea que ejecuta esto y su pila: nombre, limites y donde esta la pila ahora (la direccion de una variable local). */
static void plt_task(struct PltState *st, const char *msg)
{
	struct Task *t = FindTask(0);
	ULONG here = 0;
	char line[200];
	ULONG len = 0;

	if (!plt_on || !st->Path || st->Seq >= PLT_MAX)
		return;
#ifndef ML_PLTRACE
	if (!plt_io)
		return;
#endif
	st->Seq++;
	len = plt_dec(line, len, sizeof(line), st->Seq);
	len = plt_text(line, len, sizeof(line), " [");
	len = plt_text(line, len, sizeof(line), st->Tag);
	len = plt_text(line, len, sizeof(line), "] ");
	len = plt_text(line, len, sizeof(line), msg);
	len = plt_text(line, len, sizeof(line), " tarea '");
	len = plt_text(line, len, sizeof(line), t->tc_Node.ln_Name ? t->tc_Node.ln_Name : "?");
	len = plt_text(line, len, sizeof(line), "' ");
	len = plt_hex(line, len, sizeof(line), (ULONG)t);
	len = plt_text(line, len, sizeof(line), " SPLower=");
	len = plt_hex(line, len, sizeof(line), (ULONG)t->tc_SPLower);
	len = plt_text(line, len, sizeof(line), " SPUpper=");
	len = plt_hex(line, len, sizeof(line), (ULONG)t->tc_SPUpper);
	len = plt_text(line, len, sizeof(line), " aqui=");
	len = plt_hex(line, len, sizeof(line), (ULONG)&here);
	line[len++] = '\n';
	plt_write(st, line, len);
}

#define PLT(m)               plt_log(&plt, (m), 0, 0, 0, 0, 0)
#define PLT1(m, a)           plt_log(&plt, (m), 1, (ULONG)(a), 0, 0, 0)
#define PLT2(m, a, b)        plt_log(&plt, (m), 2, (ULONG)(a), (ULONG)(b), 0, 0)
#define PLT3(m, a, b, c)     plt_log(&plt, (m), 3, (ULONG)(a), (ULONG)(b), (ULONG)(c), 0)
#define PLT4(m, a, b, c, d)  plt_log(&plt, (m), 4, (ULONG)(a), (ULONG)(b), (ULONG)(c), (ULONG)(d))

#endif /* ML_PLTRACE_H */
