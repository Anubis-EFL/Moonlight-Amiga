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
 * in_plugin.c - intuition.mlplug: teclado y raton de una ventana de
 * Intuition, como plugin de la clase MLMK_Input (include/moonlight/
 * input_plugin.h, sfd/mlinput.sfd, docs/INTERFACES.md apartado 4).
 * Que hace y por que, paso a paso.
 *
 * Resumen:
 *   - Open pone en la ventana un puerto IDCMP PROPIO (la ventana de video se
 *     abre sin puerto) construido con la tarea y el bit de senal que da el
 *     programa. Asi es Intuition quien senala al programa cuando hay un
 *     mensaje; el codigo de este plugin solo corre dentro de las llamadas
 *     (sin retrollamadas, sin hilos).
 *   - Poll lee un mensaje, lo traduce y lo entrega como MLInputEvent.
 *   - Close lo deshace todo: ventana como estaba, puerto liberado.
 *
 * No toca hardware ni dispositivos: todo llega por el IDCMP.
 * Abrir, recoger y cerrar se hacen desde la MISMA tarea, y Close antes de
 * cerrar la ventana.
 *
 * SIN PROBAR en el Amiga (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <devices/inputevent.h>
#include <devices/input.h>
#include <proto/exec.h>

#include <moonlight/version.h>
#include <moonlight/plugdef.h>

#include "in_internal.h"
#include "in_calls.h"

extern struct ExecBase *SysBase;
struct Library *IntuitionBase;
static ULONG open_count; /* cuantos MLI_OpenTagList() siguen vivos */

const char ml_libname[] = "intuition.mlplug";
const char ml_libid[] = ML_VERSTAG("intuition.mlplug");

static LONG plug_init(void)
{
	return ML_OK;
}

const struct MLPlugDef ml_plugdef = {plug_init, 0};

/* Lo que se pide a Intuition. DELTAMOVE hace que MouseX/MouseY sean desplazamientos. */
#define IDCMP_WANTED                                                                                           \
	(IDCMP_RAWKEY | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_DELTAMOVE | IDCMP_INACTIVEWINDOW |             \
	 IDCMP_EXTENDEDMOUSE)

/* Rawkeys de la rueda segun NewMouse (solo la pulsacion cuenta). Dentro del rango de codigos de "comunicacion"
 * del teclado (0x78 a 0x7F), que por lo demas se ignoran. */
#define RAW_WHEEL_UP 0x7A
#define RAW_WHEEL_DOWN 0x7B

/* Rawkeys de los modificadores, para llevar la cuenta de cuales estan pulsados. */
#define RAW_LSHIFT 0x60
#define RAW_RSHIFT 0x61
#define RAW_CTRL 0x63
#define RAW_LALT 0x64
#define RAW_RALT 0x65
#define RAW_LAMIGA 0x66
#define RAW_RAMIGA 0x67
#define RAW_Q 0x10 /* la de Ctrl+Alt+Mayus+Q */
#define RAW_R 0x13 /* la de Ctrl+Alt+Mayus+R: soltar el raton (0.1.190) */
#define RAW_S 0x21 /* la de Ctrl+Alt+Mayus+S: el overlay de estadisticas (0.1.235: tambien sin capturar el raton) */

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

/* Abre intuition.library la primera vez; la cierra la ultima. */
static BOOL libs_open(void)
{
	if (open_count == 0)
	{
		IntuitionBase = OpenLibrary((CONST_STRPTR) "intuition.library", 36);
		if (!IntuitionBase)
			return FALSE;
	}
	open_count++;
	return TRUE;
}

static void libs_close(void)
{
	if (open_count > 0 && --open_count == 0)
	{
		CloseLibrary(IntuitionBase);
		IntuitionBase = 0;
	}
}

/* ---- Aviso de diagnostico (MLPLUGDEBUG) ------------------------------------------------------- */

/* TRUE si existe la variable de entorno MLPLUGDEBUG. Abre dos.library solo el instante de mirar. */
static BOOL debug_variable(void)
{
	struct Library *dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	char c[2];
	BOOL on;

	if (!dos)
		return FALSE;
	on = ML_DosGetVar(dos, "MLPLUGDEBUG", c, sizeof(c), 0) >= 0;
	CloseLibrary(dos);
	return on;
}

/* Escribe "intuition.mlplug: tecla rawkey 0x20 baja -> VK 0x41" en la salida de quien nos llamo. */
static void debug_key(UBYTE raw, BOOL down, UBYTE vk)
{
	struct Library *dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	static const char prefix[] = "intuition.mlplug: rawkey 0x";
	static const char hex[] = "0123456789ABCDEF";
	char line[64];
	ULONG n = 0, i;
	const char *what = down ? " baja -> VK 0x" : " sube -> VK 0x";

	if (!dos)
		return;
	for (i = 0; prefix[i]; i++)
		line[n++] = prefix[i];
	line[n++] = hex[raw >> 4];
	line[n++] = hex[raw & 15];
	for (i = 0; what[i]; i++)
		line[n++] = what[i];
	line[n++] = hex[vk >> 4];
	line[n++] = hex[vk & 15];
	line[n++] = '\n';
	ML_DosWrite(dos, ML_DosOutput(dos), line, (LONG)n);
	CloseLibrary(dos);
}

/* ---- Estado de teclas y modificadores --------------------------------------------------------- */

static BOOL key_is_down(const struct MLInput *in, UBYTE raw)
{
	return (in->KeysDown[raw >> 5] & (1UL << (raw & 31))) ? TRUE : FALSE;
}

static void key_set(struct MLInput *in, UBYTE raw, BOOL down)
{
	if (down)
		in->KeysDown[raw >> 5] |= 1UL << (raw & 31);
	else
		in->KeysDown[raw >> 5] &= ~(1UL << (raw & 31));
}

/* Los modificadores pulsados ahora: lo que dice el Qualifier del mensaje mas lo que hemos visto bajar. */
static ULONG mods_now(const struct MLInput *in, UWORD qual)
{
	ULONG m = 0;

	if ((qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) || key_is_down(in, RAW_LSHIFT) || key_is_down(in, RAW_RSHIFT))
		m |= MLIM_Shift;
	if ((qual & IEQUALIFIER_CONTROL) || key_is_down(in, RAW_CTRL))
		m |= MLIM_Ctrl;
	if ((qual & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)) || key_is_down(in, RAW_LALT) || key_is_down(in, RAW_RALT))
		m |= MLIM_Alt;
	if ((qual & (IEQUALIFIER_LCOMMAND | IEQUALIFIER_RCOMMAND)) || key_is_down(in, RAW_LAMIGA) ||
	    key_is_down(in, RAW_RAMIGA))
		m |= MLIM_Meta;
	return m;
}

static void fill_key(struct MLInputEvent *ev, UBYTE vk, BOOL down, ULONG mods)
{
	ev->Type = MLIT_Key;
	ev->u.Key.Code = vk;
	ev->u.Key.Down = down ? TRUE : FALSE;
	ev->u.Key.Modifiers = mods;
}

static void fill_button(struct MLInputEvent *ev, UWORD button, BOOL down)
{
	ev->Type = MLIT_MouseButton;
	ev->u.Button.Button = button;
	ev->u.Button.Down = down ? TRUE : FALSE;
}

/*
 * Se perdio el activo: entrega, de uno en uno, la subida de cada tecla y de
 * cada boton que seguia pulsado, para que el servidor no se quede con ninguno
 * atascado. TRUE si ha rellenado @ev.
 */
static BOOL release_next(struct MLInput *in, struct MLInputEvent *ev)
{
	ULONG raw, b;

	for (raw = 0; raw < 128; raw++)
	{
		UBYTE vk;

		if (!key_is_down(in, (UBYTE)raw))
			continue;
		key_set(in, (UBYTE)raw, FALSE);
		vk = in_vk_from_raw((UBYTE)raw);
		if (vk)
		{
			fill_key(ev, vk, FALSE, mods_now(in, 0));
			return TRUE;
		}
	}
	for (b = MLIB_Left; b <= MLIB_Right; b++)
		if (in->ButtonsDown & (1UL << b))
		{
			in->ButtonsDown &= ~(1UL << b);
			fill_button(ev, (UWORD)b, FALSE);
			return TRUE;
		}
	return FALSE;
}

/* 0.1.182 (API 1.20, MLIA_ClickToGrab): capturar y soltar el raton. */
/*
 * 0.1.191: confinar el puntero. Con el puntero invisible el real sigue a la mano por TODA la pantalla; al salir de la ventana, un clic activa otra
 * ventana (INACTIVEWINDOW) y se pierde la captura sola (log del usuario). Mientras esta capturado, si el puntero se aleja del centro de la ventana
 * se le manda a input.device un IECLASS_POINTERPOS al centro. Intuition cuenta ese salto como un movimiento (DELTAMOVE) que NO hay que mandar al
 * servidor: tras el salto, el primer movimiento mayor que 1/8 de la ventana se descarta (WarpSent). Si algo falla al abrir input.device, no hay
 * confinamiento y todo sigue como en la 0.1.190.
 */
static void warp_open(struct MLInput *in)
{
	in->WarpPort = CreateMsgPort();
	if (!in->WarpPort)
		return;
	in->WarpIO = (struct IOStdReq *)CreateIORequest(in->WarpPort, sizeof(struct IOStdReq));
	if (in->WarpIO && OpenDevice((CONST_STRPTR) "input.device", 0, (struct IORequest *)in->WarpIO, 0))
	{
		DeleteIORequest((struct IORequest *)in->WarpIO);
		in->WarpIO = 0;
	}
	if (!in->WarpIO)
	{
		DeleteMsgPort(in->WarpPort);
		in->WarpPort = 0;
	}
}

static void warp_close(struct MLInput *in)
{
	if (in->WarpIO)
	{
		CloseDevice((struct IORequest *)in->WarpIO);
		DeleteIORequest((struct IORequest *)in->WarpIO);
		in->WarpIO = 0;
	}
	if (in->WarpPort)
	{
		DeleteMsgPort(in->WarpPort);
		in->WarpPort = 0;
	}
	in->WarpSent = FALSE;
}

static LONG iabs(LONG x)
{
	return x < 0 ? -x : x;
}

/* TRUE si el puntero esta a mas de 1/4 de la ventana del centro (en x o en y). */
static BOOL pointer_far(const struct MLInput *in)
{
	const struct Window *w = in->Win;

	return (iabs((LONG)w->MouseX - (LONG)(w->Width / 2)) > (LONG)(w->Width / 4) || iabs((LONG)w->MouseY - (LONG)(w->Height / 2)) > (LONG)(w->Height / 4))
	           ? TRUE
	           : FALSE;
}

static void warp_center(struct MLInput *in)
{
	struct InputEvent ie;
	ULONG i;

	if (!in->WarpIO || in->WarpSent)
		return;
	for (i = 0; i < sizeof(ie); i++)
		((UBYTE *)&ie)[i] = 0;
	ie.ie_Class = IECLASS_POINTERPOS;
	ie.ie_Code = IECODE_NOBUTTON;
	ie.ie_position.ie_xy.ie_x = (WORD)(in->Win->LeftEdge + in->Win->Width / 2);
	ie.ie_position.ie_xy.ie_y = (WORD)(in->Win->TopEdge + in->Win->Height / 2);
	in->WarpIO->io_Command = IND_WRITEEVENT;
	in->WarpIO->io_Data = &ie;
	in->WarpIO->io_Length = sizeof(ie);
	DoIO((struct IORequest *)in->WarpIO);
	in->WarpSent = TRUE;
	in->WarpAge = 0;
}

static void capture_on(struct MLInput *in)
{
	in->Captured = TRUE;
	warp_open(in);
	ReportMouse(TRUE, in->Win);
	if (in->Sprite)
		SetPointer(in->Win, in->Sprite, 1, 1, 0, 0);
}

/* 0.1.188: con MLPLUGDEBUG, por que se solto el raton. Una linea al Output del programa: "intuition.mlplug: raton suelto: <motivo> (puntero x,y; ventana WxH)". */
static void debug_release(const struct MLInput *in, const char *why)
{
	struct Library *dos;
	char line[120];
	ULONG n = 0, i, k;
	LONG val[4];
	static const char prefix[] = "intuition.mlplug: raton suelto: ";
	static const char mid[] = " (puntero ";

	if (!in->Debug)
		return;
	dos = OpenLibrary((CONST_STRPTR) "dos.library", 36);
	if (!dos)
		return;
	for (i = 0; prefix[i]; i++)
		line[n++] = prefix[i];
	for (i = 0; why[i] && n < 70; i++)
		line[n++] = why[i];
	for (i = 0; mid[i]; i++)
		line[n++] = mid[i];
	val[0] = in->Win->MouseX;
	val[1] = in->Win->MouseY;
	val[2] = in->Win->Width;
	val[3] = in->Win->Height;
	for (k = 0; k < 4; k++)
	{
		char d[12];
		ULONG nd = 0, u;

		if (val[k] < 0)
		{
			line[n++] = '-';
			u = (ULONG)(-val[k]);
		}
		else
			u = (ULONG)val[k];
		do
		{
			d[nd++] = (char)('0' + u % 10);
			u /= 10;
		} while (u && nd < 11);
		while (nd)
			line[n++] = d[--nd];
		line[n++] = k == 0 ? ',' : (k == 1 ? ';' : (k == 2 ? 'x' : ')'));
		if (k == 1)
			line[n++] = ' ';
	}
	line[n++] = '\n';
	ML_DosWrite(dos, ML_DosOutput(dos), line, (LONG)n);
	CloseLibrary(dos);
}

static void capture_off(struct MLInput *in)
{
	in->Captured = FALSE;
	warp_close(in);
	ClearPointer(in->Win);
	ReportMouse(FALSE, in->Win);
}

/* TRUE si el puntero esta dentro de la zona de la ventana que no es borde (la barra de arrastre y los gadgets los atiende Intuition). */
static BOOL pointer_in_client(const struct MLInput *in)
{
	const struct Window *w = in->Win;

	return (w->MouseX >= w->BorderLeft && w->MouseX < w->Width - w->BorderRight && w->MouseY >= w->BorderTop &&
	        w->MouseY < w->Height - w->BorderBottom)
	           ? TRUE
	           : FALSE;
}

/* Sin capturar: de teclado solo valen Ctrl+Alt+Mayus+Q (salir) y, desde la 0.1.235, Ctrl+Alt+Mayus+S (el overlay de estadisticas: en ventana no salia hasta hacer clic para capturar). */
static BOOL quit_only(struct MLInput *in, UWORD code, UWORD qual, struct MLInputEvent *ev)
{
	BOOL mods3 = (qual & IEQUALIFIER_CONTROL) && (qual & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)) && (qual & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT));

	if ((code & 0x7F) == RAW_Q && !(code & IECODE_UP_PREFIX) && mods3)
	{
		ev->Type = MLIT_Quit;
		return TRUE;
	}
	if ((code & 0x7F) == RAW_S && !(code & IECODE_UP_PREFIX) && !(qual & IEQUALIFIER_REPEAT) && mods3)
	{
		fill_key(ev, in_vk_from_raw(RAW_S), TRUE, MLIM_Shift | MLIM_Ctrl | MLIM_Alt);   /* el nucleo la atiende y no la manda al servidor */
		return TRUE;
	}
	(void)in;
	return FALSE;
}

/* ---- Traducir un mensaje de Intuition ----------------------------------------------------------- */

/* Una tecla (RAWKEY). TRUE si hay suceso que entregar. */
static BOOL do_rawkey(struct MLInput *in, UWORD code, UWORD qual, struct MLInputEvent *ev)
{
	UBYTE raw = (UBYTE)(code & 0x7F);
	BOOL down = (code & IECODE_UP_PREFIX) ? FALSE : TRUE;
	UBYTE vk;
	ULONG mods;

	if (qual & IEQUALIFIER_REPEAT)
		return FALSE; /* el servidor tiene su propia repeticion */

	if (raw == RAW_WHEEL_UP || raw == RAW_WHEEL_DOWN) /* rueda al estilo NewMouse: solo la pulsacion */
	{
		if (!down)
			return FALSE;
		ev->Type = MLIT_MouseWheel;
		ev->u.Wheel.Amount = (raw == RAW_WHEEL_UP) ? 1 : -1;
		return TRUE;
	}
	if (raw >= 0x78) /* resto de codigos de comunicacion del teclado: no son teclas */
		return FALSE;

	vk = in_vk_from_raw(raw);
	if (in->Debug)
		debug_key(raw, down, vk);

	/* Ctrl+Alt+Mayus+Q: salir. No se envia como tecla, y se traga la subida de la Q. */
	if (raw == RAW_Q)
	{
		if (!down && in->QuitUpPending)
		{
			in->QuitUpPending = FALSE;
			return FALSE;
		}
		mods = mods_now(in, qual);
		if (down && (mods & (MLIM_Ctrl | MLIM_Alt | MLIM_Shift)) == (MLIM_Ctrl | MLIM_Alt | MLIM_Shift))
		{
			in->QuitUpPending = TRUE;
			ev->Type = MLIT_Quit;
			return TRUE;
		}
	}

	/*
	 * 0.1.190: con captura por clic, Ctrl+Alt+Mayus+R suelta el raton (y no se manda), igual que Ctrl+Alt+Mayus+Q sale: la ultima tecla es una tecla
	 * normal. Antes era Ctrl+Alt+Amiga izquierda (0.1.182 a 0.1.189), pero en el log del usuario la bajada de la tercera tecla modificadora no llegaba
	 * a la ventana. La subida de la R llegara con el raton ya suelto y se descarta.
	 */
	if (in->ClickGrab && in->Captured && down && raw == RAW_R)
	{
		mods = mods_now(in, qual);
		if ((mods & (MLIM_Ctrl | MLIM_Alt | MLIM_Shift)) == (MLIM_Ctrl | MLIM_Alt | MLIM_Shift))
		{
			in->ReleaseReq = TRUE;
			return FALSE;
		}
	}
	key_set(in, raw, down);
	if (!vk)
		return FALSE;
	fill_key(ev, vk, down, mods_now(in, qual));
	return TRUE;
}

/* Un boton del raton (MOUSEBUTTONS). */
static BOOL do_button(struct MLInput *in, UWORD code, struct MLInputEvent *ev)
{
	BOOL down = (code & IECODE_UP_PREFIX) ? FALSE : TRUE;
	UWORD button;

	switch (code & ~IECODE_UP_PREFIX)
	{
	case IECODE_LBUTTON:
		button = MLIB_Left;
		break;
	case IECODE_RBUTTON:
		button = MLIB_Right;
		break;
	case IECODE_MBUTTON:
		button = MLIB_Middle;
		break;
	default:
		return FALSE;
	}
	if (down)
		in->ButtonsDown |= 1UL << button;
	else
		in->ButtonsDown &= ~(1UL << button);
	fill_button(ev, button, down);
	return TRUE;
}

/*
 * Si el siguiente mensaje de la cola es otro movimiento, lo saca y lo
 * devuelve; si no, NULL. Con Forbid() para mirar y sacar sin que Intuition
 * meta nada en medio.
 */
static struct IntuiMessage *next_move(struct MsgPort *port)
{
	struct IntuiMessage *m = 0;
	struct Node *n;

	Forbid();
	n = port->mp_MsgList.lh_Head;
	if (n->ln_Succ && ((struct IntuiMessage *)n)->Class == IDCMP_MOUSEMOVE)
		m = (struct IntuiMessage *)GetMsg(port);
	Permit();
	return m;
}

static WORD clamp16(LONG v)
{
	return (WORD)(v > 32767 ? 32767 : (v < -32767 ? -32767 : v));
}

/* ---- Funciones comunes (posiciones 1 a 5) ------------------------------------------------------- */

/* 1. GetInfo: la ficha. No abre nada. */
static LONG INP_GetInfo(ML_REG(a0) struct MLPlugInfo *info)
{
	static const char name[] = "intuition";
	static const char desc[] = "Teclado y raton de una ventana de Intuition (IDCMP)";
	ULONG i;

	if (!info || info->Size < sizeof(struct MLPlugInfo))
		return MLERR_BADPARAM;
	info->Magic = ML_PLUG_MAGIC;
	info->ApiMajor = ML_API_MAJOR;
	info->ApiMinor = ML_API_MINOR;
	info->Kind = MLMK_Input;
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
 * 2. OpenTagList: engancha el puerto a la ventana y empieza a recoger.
 * Etiquetas: MLIA_Window (obligatoria), MLIA_SigMask (obligatoria, un solo
 * bit), MLIA_SigTask [la tarea que llama], MLIA_GrabMouse [TRUE].
 */
static struct MLInput *INP_OpenTagList(ML_REG(a0) struct TagItem *tags)
{
	LONG *err_ptr = (LONG *)tag_data(tags, MLPA_ErrorPtr, 0);
	struct Window *win = (struct Window *)tag_data(tags, MLIA_Window, 0);
	ULONG mask = tag_data(tags, MLIA_SigMask, 0);
	struct Task *task = (struct Task *)tag_data(tags, MLIA_SigTask, 0);
	BOOL grab = tag_data(tags, MLIA_GrabMouse, TRUE) ? TRUE : FALSE;
	BOOL click = tag_data(tags, MLIA_ClickToGrab, FALSE) ? TRUE : FALSE;
	struct MLInput *in;
	LONG err = ML_OK;
	ULONG bit;

	if (!win || mask == 0 || (mask & (mask - 1)) != 0) /* ventana y UN solo bit de senal */
		err = MLERR_BADPARAM;
	else if (win->UserPort) /* alguien mas lee su IDCMP */
		err = MLERR_BADSTATE;
	else if (!libs_open())
		err = MLERR_NODEVICE;
	if (err != ML_OK)
	{
		if (err_ptr)
			*err_ptr = err;
		return 0;
	}

	in = (struct MLInput *)AllocVec(sizeof(struct MLInput), MEMF_PUBLIC | MEMF_CLEAR);
	if (in)
		in->Port = (struct MsgPort *)AllocVec(sizeof(struct MsgPort), MEMF_PUBLIC | MEMF_CLEAR);
	if (!in || !in->Port)
	{
		if (in)
			FreeVec(in);
		libs_close();
		if (err_ptr)
			*err_ptr = MLERR_NOMEM;
		return 0;
	}

	/* El puerto, a mano: avisa a la tarea y al bit del programa, sin que corra codigo nuestro. */
	for (bit = 0; (mask & (1UL << bit)) == 0; bit++)
		;
	in->Port->mp_Node.ln_Type = NT_MSGPORT;
	in->Port->mp_Flags = PA_SIGNAL;
	in->Port->mp_SigBit = (UBYTE)bit;
	in->Port->mp_SigTask = task ? task : FindTask(0);
	in->Port->mp_MsgList.lh_Head = (struct Node *)&in->Port->mp_MsgList.lh_Tail;
	in->Port->mp_MsgList.lh_Tail = 0;
	in->Port->mp_MsgList.lh_TailPred = (struct Node *)&in->Port->mp_MsgList.lh_Head;

	in->Win = win;
	in->Debug = debug_variable();
	in->ReportMouseWas = (win->Flags & WFLG_REPORTMOUSE) ? TRUE : FALSE;

	/* Puerto IDCMP compartido (RKM): primero el puerto, despues las banderas. */
	win->UserPort = in->Port;
	if (!ModifyIDCMP(win, IDCMP_WANTED))
	{
		win->UserPort = 0;
		FreeVec(in->Port);
		FreeVec(in);
		libs_close();
		if (err_ptr)
			*err_ptr = MLERR_NODEVICE;
		return 0;
	}
	in->ClickGrab = click;
	in->Captured = click ? FALSE : TRUE;
	if (!click)
		ReportMouse(TRUE, win);

	if (grab || click) /* puntero invisible: un sprite de 1x1 vacio en memoria chip */
	{
		in->Sprite = (UWORD *)AllocVec(6 * sizeof(UWORD), MEMF_CHIP | MEMF_CLEAR);
		if (in->Sprite && !click) /* con captura por clic se pone al capturar */
			SetPointer(win, in->Sprite, 1, 1, 0, 0);
	}
	return in;
}

/* 3. Close: devuelve la ventana como estaba y libera. Se llama ANTES de cerrar la ventana. */
static void INP_Close(ML_REG(a0) struct MLInput *in)
{
	struct Message *m;

	if (!in)
		return;
	warp_close(in);
	if (in->Sprite)
	{
		ClearPointer(in->Win);
		FreeVec(in->Sprite);
	}
	ReportMouse(in->ReportMouseWas, in->Win);

	/* Como manda el RKM: dentro de Forbid, devolver lo pendiente, quitar el puerto y las banderas. */
	Forbid();
	while ((m = GetMsg(in->Port)) != 0)
		ReplyMsg(m);
	in->Win->UserPort = 0;
	ModifyIDCMP(in->Win, 0);
	Permit();

	FreeVec(in->Port);
	FreeVec(in);
	libs_close();
}

/* 4. GetAttr: sin atributos en la 1.0. */
static LONG INP_GetAttr(ML_REG(a0) struct MLInput *in, ML_REG(d0) ULONG attr, ML_REG(a1) ULONG *storage)
{
	if (!in || !storage)
		return MLERR_BADPARAM;
	if (attr == MLPA_SigUsed)
	{
		/* 0.3.5 (C1): 0 al abrir (el puerto IDCMP usa la senal que da el programa); 1 mientras el raton esta capturado (WarpPort de capture_on, CreateMsgPort).
		 * Es un gasto EN MARCHA, despues de lo que el programa mide antes del bucle. */
		*storage = in->WarpPort ? 1 : 0;
		return ML_OK;
	}
	if (attr == MLPA_Threading)
	{
		*storage = MLPT_OPENER; /* 0.3.5 (C2): guarda algo ligado a la tarea que hizo Open; solo se llama desde ella */
		return ML_OK;
	}
	return MLERR_UNSUPPORTED;
}

/* 5. SetAttrsTagList: sin atributos en la 1.0. */
static LONG INP_SetAttrsTagList(ML_REG(a0) struct MLInput *in, ML_REG(a1) struct TagItem *tags)
{
	if (!in)
		return MLERR_BADPARAM;
	return MLERR_UNSUPPORTED;
}

/* ---- Funciones de la clase (posicion 17 en adelante) ---------------------------------------------- */

/*
 * 17. Poll: un suceso. 1 si ha rellenado @ev, 0 si no queda ninguno.
 * Un mensaje de Intuition puede no dar suceso (una repeticion, una tecla sin
 * traduccion): se sigue con el siguiente hasta tener uno o vaciar la cola.
 */
static LONG INP_Poll(ML_REG(a0) struct MLInput *in, ML_REG(a1) struct MLInputEvent *ev)
{
	struct IntuiMessage *msg;

	if (!in || !ev)
		return 0;
	ev->Type = MLIT_None;

	if (in->Releasing)
	{
		if (release_next(in, ev))
			return 1;
		in->Releasing = FALSE;
	}

	while ((msg = (struct IntuiMessage *)GetMsg(in->Port)) != 0)
	{
		ULONG cls = msg->Class;
		UWORD code = msg->Code, qual = msg->Qualifier;
		LONG dx = msg->MouseX, dy = msg->MouseY, wheel = 0;
		BOOL got = FALSE;

		/* Lo que apunta IAddress solo vale hasta ReplyMsg(): se copia antes. */
		if (cls == IDCMP_EXTENDEDMOUSE && (code & IMSGCODE_INTUIWHEELDATA) && msg->IAddress)
			wheel = ((struct IntuiWheelData *)msg->IAddress)->WheelY;
		ReplyMsg((struct Message *)msg);

		switch (cls)
		{
		case IDCMP_RAWKEY:
			if (in->ClickGrab && !in->Captured)
				got = quit_only(in, code, qual, ev);
			else
				got = do_rawkey(in, code, qual, ev);
			break;
		case IDCMP_MOUSEBUTTONS:
			if (in->ClickGrab && !in->Captured)
			{
				if (code == IECODE_LBUTTON && pointer_in_client(in))
				{
					capture_on(in); /* el clic que captura no se manda */
					in->SwallowUp = TRUE;
				}
			}
			else if (in->SwallowUp && code == (IECODE_LBUTTON | IECODE_UP_PREFIX))
				in->SwallowUp = FALSE;
			else
				got = do_button(in, code, ev);
			break;
		case IDCMP_MOUSEMOVE:
			if (in->ClickGrab && !in->Captured)
				break;
			while ((msg = next_move(in->Port)) != 0) /* los seguidos se suman en uno */
			{
				dx += msg->MouseX;
				dy += msg->MouseY;
				ReplyMsg((struct Message *)msg);
			}
			if (in->ClickGrab && in->WarpSent)
			{
				/* el salto al centro llega como un movimiento enorme: se descarta (y con el, el poco movimiento real que se sumo con el) */
				if (iabs(dx) > (LONG)(in->Win->Width / 8) || iabs(dy) > (LONG)(in->Win->Height / 8))
				{
					dx = 0;
					dy = 0;
					in->WarpSent = FALSE;
				}
				else if (++in->WarpAge > 16)
					in->WarpSent = FALSE;
			}
			if (in->ClickGrab && in->Captured && pointer_far(in))
				warp_center(in);
			if (dx || dy)
			{
				ev->Type = MLIT_MouseMove;
				ev->u.Move.DeltaX = clamp16(dx);
				ev->u.Move.DeltaY = clamp16(dy);
				got = TRUE;
			}
			break;
		case IDCMP_EXTENDEDMOUSE:
			if (wheel && !(in->ClickGrab && !in->Captured)) /* sentido sin comprobar: se toma WheelY negativo = arriba */
			{
				ev->Type = MLIT_MouseWheel;
				ev->u.Wheel.Amount = clamp16(-wheel);
				got = TRUE;
			}
			break;
		case IDCMP_INACTIVEWINDOW:
			if (in->ClickGrab && in->Captured)
				{
					debug_release(in, "la ventana deja de ser la activa");
					capture_off(in); /* perder la ventana el activo suelta el raton */
				}
			in->Releasing = TRUE;
			got = release_next(in, ev);
			if (!got)
				in->Releasing = FALSE;
			break;
		default:
			break;
		}
		if (in->ReleaseReq)
		{
			in->ReleaseReq = FALSE;
			debug_release(in, "combinacion Ctrl+Alt+Mayus+R");
			capture_off(in);
			in->Releasing = TRUE; /* sube lo que siguiera pulsado (Ctrl, Alt...) para que no quede atascado en el servidor */
			got = release_next(in, ev);
			if (!got)
				in->Releasing = FALSE;
		}
		if (got)
			return 1;
	}
	return 0;
}

/* 18. Rumble: los mandos son de otro plugin. */
static LONG INP_Rumble(ML_REG(a0) struct MLInput *in, ML_REG(d0) ULONG pad, ML_REG(d1) ULONG low, ML_REG(d2) ULONG high)
{
	return MLERR_UNSUPPORTED;
}

/* ---- La tabla (orden = sfd/mlinput.sfd; no se cambia nunca) -------------------------------------------- */

const APTR ml_functable[] = {
    ML_CORE_FUNCS,
    (APTR)INP_GetInfo,         /* 1  -30  */
    (APTR)INP_OpenTagList,     /* 2  -36  */
    (APTR)INP_Close,           /* 3  -42  */
    (APTR)INP_GetAttr,         /* 4  -48  */
    (APTR)INP_SetAttrsTagList, /* 5  -54  */
    ML_RESERVED_6_TO_16,       /* 6..16   */
    (APTR)INP_Poll,            /* 17 -126 */
    (APTR)INP_Rumble,          /* 18 -132 */
    ML_FUNCS_END,
};
