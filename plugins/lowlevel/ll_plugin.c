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
 * ll_plugin.c - lowlevel.mlplug: mandos del Amiga como plugin de la clase MLMK_Pad (0.1.109; antes MLMK_Input) (include/moonlight/
 * input_plugin.h, API 1.11). Que hace y por que: docs/MANDOS.md apartado 4.
 *
 * Resumen:
 *   - Lee los puertos 0 a 3 con lowlevel.library (ReadJoyPort) y entrega MLIT_PadArrival / MLIT_Pad.
 *     Cubre los puertos de joystick del Amiga y los mandos USB que la pila Neptune publica por lowlevel.
 *   - NO instala interrupciones, NO crea tareas ni retrollamadas y NO toca hardware (reglas 7 y 12): todo el
 *     codigo corre dentro de las llamadas del programa, desde su tarea principal (ReadJoyPort solo admite una
 *     tarea a la vez; la primera lectura de un puerto adquiere recursos).
 *   - No avisa por senal: pide ser consultado cada 8 ms (MLIA_PollMs). MLIA_SigTask y MLIA_SigMask se aceptan
 *     y no se usan.
 *   - La traduccion (botones, eje, presencia) esta en ll_map.h, probada en el PC.
 *
 * Un Poll devuelve un suceso por llamada; la primera llamada tras vaciar la cola lee los cuatro puertos una
 * vez, asi que el programa lee lowlevel una vez por vuelta aunque haya varios sucesos.
 *
 * SIN COMPILAR CON VBCC NI PROBAR EN EL AMIGA (ver CHANGELOG.md). El orden de los botones del mando USB por
 * lowlevel y el sentido del eje Y no estan comprobados: se confirman con MLPad.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <libraries/lowlevel.h>
#include <proto/exec.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>
#include <moonlight/types.h>
#include <moonlight/input_plugin.h>

#include "ll_map.h"
#include "ll_calls.h"

extern struct ExecBase *SysBase;
#include "pltrace.h"   /* 0.1.154: traza de diagnostico (PROGDIR:MLPlugLowlevel.log) */

static struct PltState plt;
static ULONG poll_n;
struct Library *LowLevelBase;
static ULONG open_count; /* cuantos MLI_OpenTagList() siguen vivos */

const char ml_libname[] = "lowlevel.mlplug";
const char ml_libid[] = ML_VERSTAG("lowlevel.mlplug");

static LONG plug_init(void)
{
	return ML_OK;
}

const struct MLPlugDef ml_plugdef = {plug_init, 0};

/* Comprobaciones en compilacion: ll_map.h copia valores de lowlevel.h y de input_plugin.h. Si alguno no
 * coincide, el tamano del array es negativo y no compila. */
#define LL_CHECK(name, cond) typedef char ll_chk_##name[(cond) ? 1 : -1]
LL_CHECK(tmask, LLM_TYPE_MASK == JP_TYPE_MASK);
LL_CHECK(tgame, LLM_TYPE_GAMECTLR == JP_TYPE_GAMECTLR);
LL_CHECK(tmouse, LLM_TYPE_MOUSE == JP_TYPE_MOUSE);
LL_CHECK(tjoy, LLM_TYPE_JOYSTK == JP_TYPE_JOYSTK);
LL_CHECK(tnot, LLM_TYPE_NOTAVAIL == JP_TYPE_NOTAVAIL);
LL_CHECK(tunk, LLM_TYPE_UNKNOWN == JP_TYPE_UNKNOWN);
LL_CHECK(bblue, LLM_BTN_BLUE == JPF_BUTTON_BLUE);
LL_CHECK(bred, LLM_BTN_RED == JPF_BUTTON_RED);
LL_CHECK(byel, LLM_BTN_YELLOW == JPF_BUTTON_YELLOW);
LL_CHECK(bgrn, LLM_BTN_GREEN == JPF_BUTTON_GREEN);
LL_CHECK(bfwd, LLM_BTN_FORWARD == JPF_BUTTON_FORWARD);
LL_CHECK(brev, LLM_BTN_REVERSE == JPF_BUTTON_REVERSE);
LL_CHECK(bplay, LLM_BTN_PLAY == JPF_BUTTON_PLAY);
LL_CHECK(jup, LLM_JOY_UP == JPF_JOY_UP);
LL_CHECK(jdown, LLM_JOY_DOWN == JPF_JOY_DOWN);
LL_CHECK(jleft, LLM_JOY_LEFT == JPF_JOY_LEFT);
LL_CHECK(jright, LLM_JOY_RIGHT == JPF_JOY_RIGHT);
LL_CHECK(a, LLM_A == MLIP_A);
LL_CHECK(b, LLM_B == MLIP_B);
LL_CHECK(x, LLM_X == MLIP_X);
LL_CHECK(y, LLM_Y == MLIP_Y);
LL_CHECK(up, LLM_UP == MLIP_Up);
LL_CHECK(down, LLM_DOWN == MLIP_Down);
LL_CHECK(left, LLM_LEFT == MLIP_Left);
LL_CHECK(right, LLM_RIGHT == MLIP_Right);
LL_CHECK(start, LLM_START == MLIP_Start);
LL_CHECK(lsh, LLM_LSHOULDER == MLIP_LeftShoulder);
LL_CHECK(rsh, LLM_RSHOULDER == MLIP_RightShoulder);

#define POLL_MS 8          /* ritmo que se pide al programa (docs/MANDOS.md 3.4) */
#define OPEN_READS 4       /* lecturas seguidas por puerto al abrir (un joystick tarda varias en detectarse) */
#define PEND_MAX (LL_PORTS * 2) /* por puerto, como mucho una llegada o baja y un estado */

/* Una fuente de mandos abierta (lo que devuelve MLI_OpenTagList). */
struct MLInput
{
	struct LLPort Port[LL_PORTS];
	BOOL Analogue;                 /* lowlevel.library trae la lectura analogica (40.27 o mas) */
	ULONG Count;                   /* mandos presentes al abrir (MLIA_PadCount) */

	ULONG LastButtons[LL_PORTS];   /* ultimo estado entregado, para entregar solo los cambios */
	WORD LastLx[LL_PORTS], LastLy[LL_PORTS];

	struct MLInputEvent Pend[PEND_MAX]; /* sucesos de la lectura en curso */
	ULONG PendN, PendI;
	BOOL Scanned;                  /* ya se leyeron los puertos en esta vaciada de la cola */
};

/* ---- Ayudas ---------------------------------------------------------------------------- */

static ULONG tag_data(const struct TagItem *tags, ULONG id, ULONG def)
{
	while (tags)
	{
		switch (tags->ti_Tag)
		{
		case TAG_DONE:
			return def;
		case TAG_MORE:
			tags = (const struct TagItem *)tags->ti_Data;
			continue;
		case TAG_SKIP:
			tags += tags->ti_Data + 1;
			continue;
		case TAG_IGNORE:
			break;
		default:
			if (tags->ti_Tag == id)
				return tags->ti_Data;
			break;
		}
		tags++;
	}
	return def;
}

/* Abre lowlevel.library la primera vez; la cierra la ultima. */
static BOOL libs_open(void)
{
	if (open_count == 0)
	{
		LowLevelBase = OpenLibrary((CONST_STRPTR) "lowlevel.library", 40);
		if (!LowLevelBase)
			return FALSE;
	}
	open_count++;
	return TRUE;
}

static void libs_close(void)
{
	if (open_count > 0 && --open_count == 0)
	{
		CloseLibrary(LowLevelBase);
		LowLevelBase = 0;
	}
}

/* 0.1.154: lowlevel.library y la posicion -30 (ReadJoyPort) de su tabla de saltos: JMP ($4EF9) y destino. Solo lee la tabla, no el destino. */
static void trace_slot(const char *what)
{
	UBYTE *b = (UBYTE *)LowLevelBase;

	if (!b)
	{
		PLT(what);
		return;
	}
	PLT4(what, b, *(UWORD *)(b - 30), *(ULONG *)(b - 28), LowLevelBase->lib_Version);
}

/* ---- Lectura de los puertos -------------------------------------------------------------- */

static void push_arrival(struct MLInput *in, ULONG port, BOOL present)
{
	struct MLInputEvent *ev = &in->Pend[in->PendN++];

	ev->Type = MLIT_PadArrival;
	ev->u.Arrival.Index = (UWORD)port;
	ev->u.Arrival.Present = present ? TRUE : FALSE;
}

static void push_state(struct MLInput *in, ULONG port, ULONG buttons, WORD lx, WORD ly)
{
	struct MLInputEvent *ev = &in->Pend[in->PendN++];

	ev->Type = MLIT_Pad;
	ev->u.Pad.Index = (UWORD)port;
	ev->u.Pad.Reserved = 0;
	ev->u.Pad.Buttons = buttons;
	ev->u.Pad.LeftTrigger = 0; /* lowlevel no da gatillos analogicos */
	ev->u.Pad.RightTrigger = 0;
	ev->u.Pad.LeftX = lx;
	ev->u.Pad.LeftY = ly;
	ev->u.Pad.RightX = 0;      /* ni palanca derecha */
	ev->u.Pad.RightY = 0;
}

/* Lee un puerto y apunta en la cola lo que haya que entregar. */
static void scan_port(struct MLInput *in, ULONG port)
{
	struct LLPort *p = &in->Port[port];
	ULONG raw;
	int what;
	WORD lx = 0, ly = 0;
	ULONG buttons;

	PLT2("scan_port: antes de ReadJoyPort", port, p);
	trace_slot("scan_port: lowlevel.library base, JMP, destino, version");
	raw = ReadJoyPort(port);
	PLT2("scan_port: ReadJoyPort devuelve", port, raw);
	what = ll_port_read(p, raw);
	PLT3("scan_port: ll_port_read da", port, what, p->Present);
	if (what == LL_PORT_GONE)
	{
		push_arrival(in, port, FALSE);
		in->LastButtons[port] = 0;
		in->LastLx[port] = in->LastLy[port] = 0;
		return;
	}
	if (!p->Present || !ll_is_pad_type(raw))
		return;                 /* sin mando, o una lectura mala dentro del margen de espera */
	if (what == LL_PORT_ARRIVED)
		push_arrival(in, port, TRUE);

	buttons = ll_buttons(raw);
	if (in->Analogue)
	{
		ULONG araw;

		PLT1("scan_port: antes de ReadJoyPort analogico", port);
		araw = ReadJoyPort(port | LLM_ANALOGUE_PORT_MAGIC);
		PLT2("scan_port: ReadJoyPort analogico devuelve", port, araw);

		if ((araw & LLM_TYPE_MASK) == LLM_TYPE_ANALOGUE)
		{
			ULONG x = LLM_XAXIS(araw), y = LLM_YAXIS(araw);

			if (!p->HaveCenter) /* el centro es el valor de la primera lectura (docs/MANDOS.md 4.2) */
			{
				p->CenterX = (UBYTE)x;
				p->CenterY = (UBYTE)y;
				p->HaveCenter = 1;
			}
			lx = (WORD)ll_axis(x, p->CenterX);
			ly = (WORD)(-ll_axis(y, p->CenterY)); /* Y de lowlevel crece hacia abajo (SIN COMPROBAR); MLInputPad: positivo = arriba */
			if (ly == -32768)
				ly = 32767;
		}
	}
	if (what == LL_PORT_ARRIVED || buttons != in->LastButtons[port] || lx != in->LastLx[port] || ly != in->LastLy[port])
	{
		PLT3("scan_port: suceso de estado", port, buttons, in->PendN);
		push_state(in, port, buttons, lx, ly);
		in->LastButtons[port] = buttons;
		in->LastLx[port] = lx;
		in->LastLy[port] = ly;
	}
}

/* ---- Funciones comunes (posiciones 1 a 5) ------------------------------------------------------- */

/* 1. GetInfo: la ficha. No abre nada. */
static LONG LLP_GetInfo(ML_REG(a0) struct MLPlugInfo *info)
{
	static const char name[] = "lowlevel";
	static const char desc[] = "Mandos por lowlevel.library (puertos del Amiga y mandos USB de Neptune)";
	ULONG i;

	if (!info || info->Size < sizeof(struct MLPlugInfo))
		return MLERR_BADPARAM;
	info->Magic = ML_PLUG_MAGIC;
	info->ApiMajor = ML_API_MAJOR;
	info->ApiMinor = ML_API_MINOR;
	info->Kind = MLMK_Pad; /* 0.1.109: clase propia, no compite con intuition (docs/MANDOS.md 3.7) */
	for (i = 0; i < sizeof(info->Name); i++)
		info->Name[i] = 0;
	for (i = 0; i + 1 < sizeof(info->Name) && name[i]; i++)
		info->Name[i] = (UBYTE)name[i];
	for (i = 0; i < sizeof(info->Description); i++)
		info->Description[i] = 0;
	for (i = 0; i + 1 < sizeof(info->Description) && desc[i]; i++)
		info->Description[i] = (UBYTE)desc[i];
	info->Priority = ML_PRIORITY_SOFTWARE;
	return ML_OK;
}

/*
 * 2. OpenTagList: abre lowlevel.library y cuenta los mandos presentes con unas pocas lecturas seguidas.
 * Etiquetas: solo MLPA_ErrorPtr; MLIA_SigTask y MLIA_SigMask se aceptan y se ignoran.
 */
static struct MLInput *LLP_OpenTagList(ML_REG(a0) struct TagItem *tags)
{
	LONG *err_ptr = (LONG *)tag_data(tags, MLPA_ErrorPtr, 0);
	struct MLInput *in;
	ULONG port, k;

	if (open_count == 0)
		plt_start(&plt, "lowlevel", "PROGDIR:MLPlugLowlevel.log", "T:MLPlugLowlevel.log");
	plt_on = 1;
	plt_task(&plt, "OpenTagList");
	PLT4("OpenTagList: tamanos MLInput, MLInputEvent, LLPort; abiertas", sizeof(struct MLInput), sizeof(struct MLInputEvent), sizeof(struct LLPort), open_count);
	plt_on = 0;   /* 0.1.155: Open calla (cada linea cuesta ~60 ms); solo se cuenta el final */
	if (!libs_open())
	{
		if (err_ptr)
			*err_ptr = MLERR_NODEVICE;
		return 0;
	}
	trace_slot("OpenTagList: lowlevel.library base, JMP, destino, version");
	in = (struct MLInput *)AllocVec(sizeof(struct MLInput), MEMF_PUBLIC | MEMF_CLEAR);
	PLT1("OpenTagList: AllocVec del flujo da", in);
	if (!in)
	{
		libs_close();
		if (err_ptr)
			*err_ptr = MLERR_NOMEM;
		return 0;
	}
	for (port = 0; port < LL_PORTS; port++)
		ll_port_init(&in->Port[port]);
	in->Analogue = ll_has_analogue(LowLevelBase->lib_Version, LowLevelBase->lib_Revision) ? TRUE : FALSE;

	/* Un joystick o un ratón se detecta con varias lecturas; un pad CD32 de inmediato. Sin esperar entre ellas. */
	for (k = 0; k < OPEN_READS; k++)
		for (port = 0; port < LL_PORTS; port++)
		{
			ULONG r0;

			if (k < 2)
				PLT2("OpenTagList: antes de ReadJoyPort; vuelta, puerto", k, port);
			r0 = ReadJoyPort(port);
			if (k < 2)
				PLT3("OpenTagList: ReadJoyPort devuelve; vuelta, puerto, valor", k, port, r0);
			(void)ll_port_read(&in->Port[port], r0);
		}
	for (port = 0; port < LL_PORTS; port++)
		if (in->Port[port].Present)
		{
			in->Count++;
			in->Port[port].Announced = 0; /* la llegada se entrega en el primer Poll */
		}
	plt_on = 1;
	PLT3("OpenTagList: listo; mandos, Analogue, flujo", in->Count, in->Analogue, in);
	plt_on = 0;
	return in;
}

/* 3. Close: no hay nada que devolver (solo se leyo). */
static void LLP_Close(ML_REG(a0) struct MLInput *in)
{
	if (!in)
		return;
	FreeVec(in);
	libs_close();
}

/* 4. GetAttr: MLIA_PadCount y MLIA_PollMs (API 1.11). */
static LONG LLP_GetAttr(ML_REG(a0) struct MLInput *in, ML_REG(d0) ULONG attr, ML_REG(a1) ULONG *storage)
{
	if (!in || !storage)
		return MLERR_BADPARAM;
	if (attr == MLPA_SigUsed)
	{
		*storage = 0; /* 0.3.5 (C1): el codigo del plugin no reserva senales ni puertos (se consulta por tiempo); lo que gaste lowlevel.library no se cuenta */
		return ML_OK;
	}
	if (attr == MLPA_Threading)
	{
		*storage = MLPT_OPENER; /* 0.3.5 (C2): guarda algo ligado a la tarea que hizo Open; solo se llama desde ella */
		return ML_OK;
	}
	if (attr == MLIA_PadCount)
	{
		*storage = in->Count;
		return ML_OK;
	}
	if (attr == MLIA_PollMs)
	{
		*storage = POLL_MS;
		return ML_OK;
	}
	return MLERR_UNSUPPORTED;
}

/* 5. SetAttrsTagList: sin atributos. */
static LONG LLP_SetAttrsTagList(ML_REG(a0) struct MLInput *in, ML_REG(a1) struct TagItem *tags)
{
	if (!in)
		return MLERR_BADPARAM;
	return MLERR_UNSUPPORTED;
}

/* ---- Funciones de la clase (posicion 17 en adelante) ---------------------------------------------- */

/*
 * 17. Poll: un suceso. 1 si ha rellenado @ev, 0 si no queda ninguno.
 * Con la cola vacia y sin leer aun en esta vaciada, lee los cuatro puertos una vez; si no sale ningun suceso,
 * devuelve 0 y la proxima vaciada vuelve a leer.
 */
static LONG LLP_Poll(ML_REG(a0) struct MLInput *in, ML_REG(a1) struct MLInputEvent *ev)
{
	poll_n++;
	plt_on = (poll_n <= 8 || (poll_n % 500) == 0);
	PLT4("Poll: entra; numero, flujo, suceso, PendI", poll_n, in, ev, in ? in->PendI : 0);
	if (poll_n <= 3)
		plt_task(&plt, "Poll");
	if (!in || !ev)
		return 0;
	if (in->PendI >= in->PendN)
	{
		ULONG port;

		in->PendN = in->PendI = 0;
		if (in->Scanned)
		{
			in->Scanned = FALSE;
			PLT("Poll: cola vaciada y ya leida: devuelve 0");
			return 0;
		}
		for (port = 0; port < LL_PORTS; port++)
			scan_port(in, port);
		PLT2("Poll: puertos leidos; PendN, Analogue", in->PendN, in->Analogue);
		if (in->PendN == 0)
		{
			PLT("Poll: nada que entregar: devuelve 0");
			return 0;
		}
		in->Scanned = TRUE;
	}
	PLT2("Poll: entrega un suceso; PendI, tipo", in->PendI, in->Pend[in->PendI].Type);
	*ev = in->Pend[in->PendI++];
	PLT("Poll: suceso copiado: devuelve 1");
	return 1;
}

/* 18. Rumble: la vibracion esta apuntada para mas adelante (docs/MANDOS.md apartado 7). */
static LONG LLP_Rumble(ML_REG(a0) struct MLInput *in, ML_REG(d0) ULONG pad, ML_REG(d1) ULONG low, ML_REG(d2) ULONG high)
{
	return MLERR_UNSUPPORTED;
}

/* ---- La tabla (orden = sfd/mlinput.sfd; no se cambia nunca) -------------------------------------------- */

const APTR ml_functable[] = {
    ML_CORE_FUNCS,
    (APTR)LLP_GetInfo,         /* 1  -30  */
    (APTR)LLP_OpenTagList,     /* 2  -36  */
    (APTR)LLP_Close,           /* 3  -42  */
    (APTR)LLP_GetAttr,         /* 4  -48  */
    (APTR)LLP_SetAttrsTagList, /* 5  -54  */
    ML_RESERVED_6_TO_16,       /* 6..16   */
    (APTR)LLP_Poll,            /* 17 -126 */
    (APTR)LLP_Rumble,          /* 18 -132 */
    ML_FUNCS_END,
};
