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
 * gui_deps.c - la comprobacion de dependencias. Ver gui_deps.h.
 *
 * Reglas:
 *  - Las bibliotecas normales se abren con OpenLibrary(nombre, 0) para leer lib_Version y lib_Revision y se cierran en el acto.
 *  - videocodec.library, videocore.codec y vchiq.device NO se abren: solo se mira que el fichero este y se lee su cadena $VER (como el
 *    comando Version). videocodec.library arranca la conexion con el VideoCore al abrirse y la guia dice que solo la abre un Proceso; una
 *    comprobacion de dependencias no debe tocar el hardware. Para eso hay VCInfo (C:), el del propio paquete.
 *  - Picasso96API.library: se abre y se pregunta por la memoria de cada placa (p96GetBoardDataTagList, Picasso96API.doc: solo lectura).
 *    Los numeros de funcion (-180 y -186) salen de Picasso96API_lib.fd contando como vc_calls.h (comprobado con -42, -90 y -102).
 *  - cma.resource (0.3.8) es un recurso de la ROM de Emu68: se mira con OpenResource(), sin tocar nada (el mismo comprobante que VCInfo).
 *  - Con pr_WindowPtr = -1 durante toda la comprobacion, para que DOS no pida volumenes.
 */
#include <stdio.h>
#include <string.h>

#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/execbase.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <utility/tagitem.h>
#include <proto/exec.h>
#include <proto/dos.h>

#include "gui_deps.h"
#include "stream/mlloc.h"

/* ---- Picasso96: las dos llamadas (Picasso96API_lib.fd) y las etiquetas (libraries/Picasso96.h, apartados de P96GetRTGData/P96GetBoardData) ---- */

LONG ML_p96GetRTGDataTagList(__reg("a6") struct Library *b, __reg("a0") struct TagItem *tags) = "\tjsr\t-180(a6)";
LONG ML_p96GetBoardDataTagList(__reg("a6") struct Library *b, __reg("d0") ULONG board, __reg("a0") struct TagItem *tags) = "\tjsr\t-186(a6)";

#define P96RD_NumberOfBoards (TAG_USER + 0x40000 + 96 + 1)
#define P96BD_BoardName (TAG_USER + 0x50000 + 96 + 1)
#define P96BD_TotalMemory (TAG_USER + 0x50000 + 96 + 4)
#define P96BD_FreeMemory (TAG_USER + 0x50000 + 96 + 5)
#define P96BD_LargestFreeMemory (TAG_USER + 0x50000 + 96 + 6)

#define MAX_BOARDS 4
#define VER_SCAN_CHUNK 4096
#define VER_SCAN_KEEP 128

/* Los grupos, en el orden en que salen. */
enum { G_NET, G_VIDEO, G_AUDIO, G_UI, G_PAD, G_SYS };

static void put(UBYTE *dst, ULONG size, const char *src)
{
	ULONG i = 0;

	while (i + 1 < size && src[i])
	{
		dst[i] = (UBYTE)src[i];
		i++;
	}
	dst[i] = 0;
}

/* Parte una nota larga en lineas de unos NOTE_WIDTH caracteres cambiando por '\n' el ultimo espacio antes de pasarse (0.1.301): asi la ventana no sale ancha. */
#define NOTE_WIDTH 36
static void wrap_note(UBYTE *s)
{
	ULONG i, lineStart = 0, lastSpace = 0;
	BOOL haveSpace = FALSE;

	for (i = 0; s[i]; i++)
	{
		if (s[i] == '\n')
		{
			lineStart = i + 1;
			haveSpace = FALSE;
		}
		else if (s[i] == ' ')
		{
			lastSpace = i;
			haveSpace = TRUE;
		}
		if (i - lineStart >= NOTE_WIDTH && haveSpace)
		{
			s[lastSpace] = '\n';
			lineStart = lastSpace + 1;
			haveSpace = FALSE;
		}
	}
}

static struct MLGuiDep *add(struct MLGuiDeps *d, UBYTE group, const char *name)
{
	struct MLGuiDep *it;

	if (d->Count >= MLG_DEP_MAX)
		return 0;
	it = &d->Item[d->Count++];
	memset(it, 0, sizeof(*it));
	it->Group = group;
	it->State = MLGD_Ok;
	put(it->Name, MLG_DEP_NAME, name);
	return it;
}

static void fail(struct MLGuiDep *it, const char *value, long noteId)
{
	it->State = MLGD_Fail;
	put(it->Value, MLG_DEP_VALUE, value);
	if (noteId)
		put(it->Note, MLG_DEP_NOTE, MLLoc_Str(noteId));
}

static BOOL file_exists(const char *path)
{
	BPTR l = Lock((CONST_STRPTR)path, ACCESS_READ);

	if (!l)
		return FALSE;
	UnLock(l);
	return TRUE;
}

/*
 * La version de un fichero (biblioteca, dispositivo, clase) leyendo su cadena "$VER: nombre 0.5 (fecha)" sin abrirlo como biblioteca.
 * Devuelve TRUE y @out = "0.5" si la encuentra. Lee a trozos y se queda con el final de cada uno por si la cadena cae entre dos.
 */
static BOOL file_version(const char *path, char *out, ULONG size)
{
	static UBYTE buf[VER_SCAN_KEEP + VER_SCAN_CHUNK + 8];
	BPTR fh = Open((CONST_STRPTR)path, MODE_OLDFILE);
	LONG carry = 0, n;
	BOOL found = FALSE;

	out[0] = 0;
	if (!fh)
		return FALSE;
	while (!found && (n = Read(fh, buf + carry, VER_SCAN_CHUNK)) > 0)
	{
		LONG len = carry + n, i;
		BOOL last = n < VER_SCAN_CHUNK;

		for (i = 0; i + 5 <= len; i++)
		{
			if (buf[i] == '$' && buf[i + 1] == 'V' && buf[i + 2] == 'E' && buf[i + 3] == 'R' && buf[i + 4] == ':' && (last || i < len - 100))
			{
				LONG j = i + 5;
				ULONG o = 0;

				while (j < len && buf[j] == ' ')
					j++;
				/* la primera palabra que empieza por cifra es la version */
				while (j < len && buf[j] >= ' ')
				{
					if (buf[j] >= '0' && buf[j] <= '9' && (j == i + 5 || buf[j - 1] == ' '))
					{
						while (j < len && ((buf[j] >= '0' && buf[j] <= '9') || buf[j] == '.') && o + 1 < size)
							out[o++] = (char)buf[j++];
						found = o > 0;
						break;
					}
					j++;
				}
				out[o] = 0;
				break;
			}
		}
		if (found || last)
			break;
		memmove(buf, buf + len - VER_SCAN_KEEP, VER_SCAN_KEEP);
		carry = VER_SCAN_KEEP;
	}
	Close(fh);
	return found;
}

/* Una biblioteca que se abre de verdad (lib_Version.lib_Revision) y se cierra. @minVer 0 = cualquiera. */
static void check_lib(struct MLGuiDeps *d, UBYTE group, const char *name, ULONG minVer, long noteId)
{
	struct MLGuiDep *it = add(d, group, name);
	struct Library *lib;
	char v[MLG_DEP_VALUE];

	if (!it)
		return;
	lib = OpenLibrary((CONST_STRPTR)name, 0);
	if (!lib)
	{
		fail(it, MLLoc_Str(MSG_DEP_V_MISSING), noteId);
		return;
	}
	sprintf(v, "%lu.%lu", (unsigned long)lib->lib_Version, (unsigned long)lib->lib_Revision);
	put(it->Value, MLG_DEP_VALUE, v);
	if (minVer > 0 && lib->lib_Version < minVer)
	{
		char n[MLG_DEP_NOTE];

		it->State = MLGD_Fail;
		sprintf(n, MLLoc_Str(MSG_DEP_N_OLD), (long)minVer);
		put(it->Note, MLG_DEP_NOTE, n);
	}
	CloseLibrary(lib);
}

/* Un fichero que no se abre: esta o no (en uno de dos sitios) y, si esta, su version. */
static void check_file(struct MLGuiDeps *d, UBYTE group, const char *name, const char *path1, const char *path2, long noteId)
{
	struct MLGuiDep *it = add(d, group, name);
	const char *path = 0;
	char v[MLG_DEP_VALUE];

	if (!it)
		return;
	if (file_exists(path1))
		path = path1;
	else if (path2 && file_exists(path2))
		path = path2;
	if (!path)
	{
		fail(it, MLLoc_Str(MSG_DEP_V_MISSING), noteId);
		return;
	}
	if (file_version(path, v, sizeof(v)))
		put(it->Value, MLG_DEP_VALUE, v);
	else
		put(it->Value, MLG_DEP_VALUE, MLLoc_Str(MSG_DEP_V_YES));
}

/*
 * 0.3.8: un recurso del sistema (no es un fichero ni una biblioteca): esta o no. Se pregunta con OpenResource() (exec.library, Autodocs/exec.doc:
 * devuelve el puntero si el recurso esta instalado o NULL; no hay CloseResource) y no se toca nada de el. Es la misma comprobacion que hace VCInfo
 * (emu68-vchiq-library-0.5, tools/VCInfo.c) con cma.resource, que viene en la ROM de Emu68 con dtoverlay=cma en el config.txt de la Pi.
 */
static void check_resource(struct MLGuiDeps *d, UBYTE group, const char *name, long noteId)
{
	struct MLGuiDep *it = add(d, group, name);

	if (!it)
		return;
	if (OpenResource((CONST_STRPTR)name) == NULL)
		fail(it, MLLoc_Str(MSG_DEP_V_MISSING), noteId);
	else
		put(it->Value, MLG_DEP_VALUE, MLLoc_Str(MSG_DEP_V_YES));
}

/* Picasso96API.library y, por cada placa, su memoria (solo lectura, sin bloqueo: el dato puede cambiar mientras se lee). */
static void check_p96(struct MLGuiDeps *d)
{
	struct MLGuiDep *it = add(d, G_VIDEO, "Picasso96API.library");
	struct Library *lib;
	char v[MLG_DEP_VALUE];
	ULONG boards = 0, b;
	struct TagItem tl[2];

	if (!it)
		return;
	lib = OpenLibrary((CONST_STRPTR) "Picasso96API.library", 0);
	if (!lib)
	{
		fail(it, MLLoc_Str(MSG_DEP_V_MISSING), MSG_DEP_N_P96);
		return;
	}
	sprintf(v, "%lu.%lu", (unsigned long)lib->lib_Version, (unsigned long)lib->lib_Revision);
	put(it->Value, MLG_DEP_VALUE, v);
	if (lib->lib_Version < 2)
	{
		char n[MLG_DEP_NOTE];

		it->State = MLGD_Fail;
		sprintf(n, MLLoc_Str(MSG_DEP_N_OLD), 2L);
		put(it->Note, MLG_DEP_NOTE, n);
	}
	tl[0].ti_Tag = P96RD_NumberOfBoards;
	tl[0].ti_Data = (ULONG)&boards;
	tl[1].ti_Tag = TAG_DONE;
	tl[1].ti_Data = 0;
	ML_p96GetRTGDataTagList(lib, tl);
	if (boards > MAX_BOARDS)
		boards = MAX_BOARDS;
	for (b = 0; b < boards; b++)
	{
		struct TagItem bl[5];
		STRPTR name = 0;
		ULONG total = 0, freeMem = 0, largest = 0;
		struct MLGuiDep *bi;
		char s[MLG_DEP_NOTE];

		bl[0].ti_Tag = P96BD_BoardName;
		bl[0].ti_Data = (ULONG)&name;
		bl[1].ti_Tag = P96BD_TotalMemory;
		bl[1].ti_Data = (ULONG)&total;
		bl[2].ti_Tag = P96BD_FreeMemory;
		bl[2].ti_Data = (ULONG)&freeMem;
		bl[3].ti_Tag = P96BD_LargestFreeMemory;
		bl[3].ti_Data = (ULONG)&largest;
		bl[4].ti_Tag = TAG_DONE;
		bl[4].ti_Data = 0;
		if (ML_p96GetBoardDataTagList(lib, b, bl) < 0)
			continue;
		bi = add(d, G_VIDEO, name ? (const char *)name : "?");
		if (!bi)
			break;
		sprintf(s, MLLoc_Str(MSG_DEP_V_MB), (long)(total / (1024UL * 1024UL)));
		put(bi->Value, MLG_DEP_VALUE, s);
		sprintf(s, MLLoc_Str(MSG_DEP_N_BOARD), (long)(freeMem / (1024UL * 1024UL)), (long)(largest / (1024UL * 1024UL)));
		put(bi->Note, MLG_DEP_NOTE, s);
	}
	CloseLibrary(lib);
}

/* Las clases de ReAction son ficheros de SYS:Classes: se mira cuales faltan. */
static void check_reaction(struct MLGuiDeps *d)
{
	static const char *const cls[] = {"window.class",        "gadgets/layout.gadget",   "gadgets/button.gadget", "gadgets/string.gadget",
	                                  "gadgets/integer.gadget", "gadgets/chooser.gadget", "gadgets/checkbox.gadget", "gadgets/clicktab.gadget",
	                                  "gadgets/virtual.gadget", "images/label.image",     "images/bitmap.image"};
	struct MLGuiDep *it = add(d, G_UI, "ReAction");
	ULONG i, missing = 0;
	char path[64];

	if (!it)
		return;
	for (i = 0; i < sizeof(cls) / sizeof(cls[0]); i++)
	{
		sprintf(path, "SYS:Classes/%s", cls[i]);
		if (!file_exists(path))
		{
			struct MLGuiDep *m = add(d, G_UI, cls[i]);

			missing++;
			if (m)
				fail(m, MLLoc_Str(MSG_DEP_V_MISSING), 0);
		}
	}
	if (missing == 0)
		put(it->Value, MLG_DEP_VALUE, MLLoc_Str(MSG_DEP_V_COMPLETE));
	else
	{
		char v[MLG_DEP_VALUE];

		sprintf(v, MLLoc_Str(MSG_DEP_V_MISSING_N), (long)missing);
		fail(it, v, MSG_DEP_N_RA);
	}
}

static void check_exec(struct MLGuiDeps *d)
{
	struct MLGuiDep *it = add(d, G_SYS, "exec.library");
	char v[MLG_DEP_VALUE];

	if (!it)
		return;
	sprintf(v, "%lu.%lu", (unsigned long)SysBase->LibNode.lib_Version, (unsigned long)SysBase->LibNode.lib_Revision);
	put(it->Value, MLG_DEP_VALUE, v);
}

void GUID_Check(struct MLGuiDeps *d)
{
	struct Process *me = (struct Process *)FindTask(NULL);
	APTR oldWin = 0;
	BOOL isProc = me->pr_Task.tc_Node.ln_Type == NT_PROCESS;

	memset(d, 0, sizeof(*d));
	d->Size = sizeof(*d);
	if (isProc)
	{
		oldWin = me->pr_WindowPtr;
		me->pr_WindowPtr = (APTR)-1;
	}
	put(d->GroupTitle[G_NET], MLG_DEP_TITLE, MLLoc_Str(MSG_DEP_G_NET));
	put(d->GroupTitle[G_VIDEO], MLG_DEP_TITLE, MLLoc_Str(MSG_DEP_G_VIDEO));
	put(d->GroupTitle[G_AUDIO], MLG_DEP_TITLE, MLLoc_Str(MSG_DEP_G_AUDIO));
	put(d->GroupTitle[G_UI], MLG_DEP_TITLE, MLLoc_Str(MSG_DEP_G_UI));
	put(d->GroupTitle[G_PAD], MLG_DEP_TITLE, MLLoc_Str(MSG_DEP_G_PAD));
	put(d->GroupTitle[G_SYS], MLG_DEP_TITLE, MLLoc_Str(MSG_DEP_G_SYS));
	d->Groups = G_SYS + 1;

	/* Red: la pila con su version y AmiSSL v5 o superior (docs/DEPENDENCIAS.md) */
	{
		struct MLGuiDep *it = add(d, G_NET, "bsdsocket.library");
		struct Library *lib;

		if (it)
		{
			lib = OpenLibrary((CONST_STRPTR) "bsdsocket.library", 0);
			if (!lib)
				fail(it, MLLoc_Str(MSG_DEP_V_MISSING), MSG_DEP_N_BSD);
			else
			{
				char v[MLG_DEP_VALUE];

				sprintf(v, "%lu.%lu", (unsigned long)lib->lib_Version, (unsigned long)lib->lib_Revision);
				put(it->Value, MLG_DEP_VALUE, v);
				if (lib->lib_Version < 4)
				{
					char n[MLG_DEP_NOTE];

					it->State = MLGD_Fail;
					sprintf(n, MLLoc_Str(MSG_DEP_N_OLD), 4L);
					put(it->Note, MLG_DEP_NOTE, n);
				}
				else if (lib->lib_IdString) /* "bsdsocket.library 4.1 (...)": dice que pila es */
				{
					char id[MLG_DEP_NOTE];
					ULONG i = 0;

					while (i + 1 < sizeof(id) && ((const char *)lib->lib_IdString)[i] >= ' ')
					{
						id[i] = ((const char *)lib->lib_IdString)[i];
						i++;
					}
					id[i] = 0;
					put(it->Note, MLG_DEP_NOTE, id);
					wrap_note(it->Note);
				}
				CloseLibrary(lib);
			}
		}
	}
	check_lib(d, G_NET, "amisslmaster.library", 5, MSG_DEP_N_SSL);

	/* Video: sin abrir videocodec (ver arriba) */
	check_file(d, G_VIDEO, "videocodec.library", "LIBS:videocodec.library", 0, MSG_DEP_N_VC);
	check_file(d, G_VIDEO, "videocore.codec", "LIBS:videocodec/videocore.codec", 0, MSG_DEP_N_VCCODEC);
	check_file(d, G_VIDEO, "rpivid.codec", "LIBS:videocodec/rpivid.codec", 0, MSG_DEP_N_RPIVID); /* 0.4: opcional, solo H.265 */
	check_file(d, G_VIDEO, "vchiq.device", "DEVS:vchiq.device", 0, MSG_DEP_N_VCHIQ);
	check_resource(d, G_VIDEO, "cma.resource", MSG_DEP_N_CMA); /* 0.3.8: dtoverlay=cma en el config.txt de la Pi */
	check_p96(d);

	/* Audio */
	check_file(d, G_AUDIO, "ahi.device", "DEVS:ahi.device", 0, MSG_DEP_N_AHI);
	check_lib(d, G_AUDIO, "opusfile.library", 0, MSG_DEP_N_OPUS);

	/* Interfaz */
	check_lib(d, G_UI, "muimaster.library", 0, MSG_DEP_N_MUI);
	check_file(d, G_UI, "Guigfx.mcc", "MUI:Libs/MUI/Guigfx.mcc", "LIBS:MUI/Guigfx.mcc", MSG_DEP_N_GUIGFX);
	check_lib(d, G_UI, "guigfx.library", 15, MSG_DEP_N_GUIGFX);
	check_lib(d, G_UI, "render.library", 0, MSG_DEP_N_GUIGFX);
	/* 0.1.303/304: las caratulas (MUI por guigfx.library, ReAction por bitmap.image) se cargan con datatypes: sin png.datatype el recuadro queda vacio.
	 * Dos ficheros, cada uno con su $VER si lo lleva: la clase y el descriptor (que sin la clase no carga y sin el descriptor no se reconoce el PNG).
	 * Las rutas SYS:Classes/DataTypes/png.datatype y DEVS:DataTypes/png las indico el usuario (el NDK no dice donde se instalan; la biblioteca no
	 * tiene funcion para buscar un datatype por nombre). */
	check_file(d, G_UI, "png.datatype", "SYS:Classes/DataTypes/png.datatype", 0, MSG_DEP_N_PNG);
	check_file(d, G_UI, "png (descriptor)", "DEVS:DataTypes/png", 0, MSG_DEP_N_PNGDESC);
	check_reaction(d);

	/* Mandos y sistema */
	check_lib(d, G_PAD, "lowlevel.library", 0, MSG_DEP_N_LOWLEVEL);
	check_exec(d);
	check_lib(d, G_SYS, "iffparse.library", 0, MSG_DEP_N_IFF);
	check_lib(d, G_SYS, "locale.library", 38, MSG_DEP_N_LOCALE);

	if (isProc)
		me->pr_WindowPtr = oldWin;
}
