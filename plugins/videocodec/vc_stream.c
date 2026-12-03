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
 * vc_stream.c - la sesion de videocodec.library de videocodec.mlplug.
 *
 * Una sesion de decodificador H.264 con salida RGB16 directa a las tres
 * partes de la pantalla (vc_screen.c). Se maneja por sondeo:
 *
 *   - paquetes de entrada: la biblioteca devuelve vacios (VCIT_PacketReturned);
 *     se guardan libres y se rellenan con los bytes del fotograma;
 *   - imagenes: llegan como VCIT_Frame, ya escritas en una parte de la
 *     pantalla; se muestra esa parte y se suelta la que acaba de ocultarse;
 *   - sucesos: VCEV_StreamInfo (tamano del flujo), VCEV_Error (la sesion ha
 *     fallado), VCEV_EndOfStream (ya salio todo lo que quedaba tras el fin).
 *   - las partes de la pantalla (v->NumParts) se importan nada mas abrir la sesion.
 *   - las esperas por un paquete libre son acotadas (temporizador): ni un Ctrl-C ni una parte retenida pueden
 *     dejar la tarea parada para siempre (0.1.55).
 *
 * Todo ocurre dentro de las llamadas del programa (MLV_Submit): la
 * biblioteca no llama de vuelta y este plugin no crea tareas.
 *
 * Probado en el Amiga desde la 0.1.9 (ver CHANGELOG.md).
 */
#include <exec/types.h>
#include <dos/dos.h> /* SIGBREAKF_CTRL_C */
#include <proto/exec.h>

#include "vc_internal.h"

/* ---- Medicion de tiempos --------------------------------------------------------------------- */

/* La hora del reloj E (solo la parte baja: basta para restar tiempos cortos). 0 si no hay reloj. */
static ULONG ticks(struct MLVideo *v)
{
	struct EClockVal ev;

	if (!v->Prof.Timer)
		return 0;
	ML_ReadEClock(v->Prof.Timer, &ev);
	return ev.ev_lo;
}

/* Como ticks(), pero solo con MLPLUGDEBUG: sin ella no se mide y no cuesta nada. */
static ULONG now(struct MLVideo *v)
{
	return vc_debug_on ? ticks(v) : 0;
}

/* 0.1.87 (MEDIDAS.md 12): las llamadas que se cronometran y se anotan si pasan de 10 ms */
#define SC_OPEN 1    /* VC_OpenSessionTagList */
#define SC_IMPALL 2  /* import_parts entera */
#define SC_IMPORT 3  /* VC_ImportFrame */
#define SC_RELEASE 4 /* VC_ReleaseFrame */
#define SC_SEND 5    /* VC_SendPacket de un fotograma */
#define SC_POLL 6    /* VC_Poll */
#define SC_SHOW 7    /* mostrar parte: RyOffset + ScrollVPort */
#define SC_SUBMIT 8  /* vc_stream_submit entera */
#define SLOW_MAX 16

/* Anota la llamada si empezo en @t0 (de now(): 0 sin MLPLUGDEBUG, y entonces no hace nada) y duro 10 ms o mas. */
static void slow_note(struct MLVideo *v, ULONG id, ULONG arg, ULONG t0)
{
	struct MLProfile *p = &v->Prof;
	ULONG t1, dt;

	if (!t0 || !p->Timer)
		return;
	t1 = ticks(v);
	dt = t1 - t0;
	if ((LONG)dt < 0 || dt < p->Freq / 100) /* 10 ms */
		return;
	p->SlowTotal++;
	if (p->SlowN < SLOW_MAX)
	{
		p->Slow[p->SlowN].At = t1 - p->T0;
		p->Slow[p->SlowN].Dur = dt;
		p->Slow[p->SlowN].Id = id;
		p->Slow[p->SlowN].Arg = arg;
		p->SlowN++;
	}
}

/*
 * 0.1.84 (API 1.7): ticks -> us con enteros de 32 bits. Devuelve 0 y pone *ok a FALSE si no hay reloj, si la diferencia es
 * negativa o pasa de unos 5 s (4 000 000 ticks): no se anota.
 */
static ULONG ticks_to_us(const struct MLVideo *v, ULONG dt, BOOL *ok)
{
	ULONG per_ms = v->Prof.Freq / 1000;

	if (per_ms == 0 || (LONG)dt < 0 || dt > 4000000UL)
	{
		*ok = FALSE;
		return 0;
	}
	*ok = TRUE;
	return (dt * 1000UL) / per_ms;
}

/* Anota la hora de entrada de un fotograma con datos (anillo de SUB_RING; si se llena se pierde el mas antiguo). */
static void sub_push(struct MLVideo *v, ULONG t)
{
	struct MLProfile *p = &v->Prof;

	if (!p->Timer)
		return;
	if (p->SubHead - p->SubTail >= SUB_RING)
		p->SubTail++;
	p->SubTick[p->SubHead % SUB_RING] = t;
	p->SubHead++;
}

/* Sale una imagen del decodificador: se saca la hora de entrada mas antigua y se anota la diferencia. */
static void sub_pop(struct MLVideo *v)
{
	struct MLProfile *p = &v->Prof;
	ULONG t0, us, fly;
	BOOL ok;

	if (!p->Timer || p->SubHead == p->SubTail)
		return;
	fly = p->SubHead - p->SubTail; /* 0.1.85 (API 1.8): fotogramas dentro del decodificador, el que sale incluido */
	v->Stats.InflightSum += fly;
	if (fly > v->Stats.InflightMax)
		v->Stats.InflightMax = fly;
	t0 = p->SubTick[p->SubTail % SUB_RING];
	p->SubTail++;
	us = ticks_to_us(v, ticks(v) - t0, &ok);
	if (!ok)
		return;
	v->Stats.DecodeCount++;
	v->Stats.DecodeSumUs += us;
	if (us > v->Stats.DecodeMaxUs)
		v->Stats.DecodeMaxUs = us;
}

static void prof_open(struct MLVideo *v)
{
	struct EClockVal ev;

	/*
	 * El reloj se abre siempre: desde la 0.1.54 lo necesita la retencion de partes (ticks()). Lo que solo se hace
	 * con MLPLUGDEBUG es medir (now()) y escribir (prof_close()).
	 */
	v->Prof.Req = (struct timerequest *)AllocVec(sizeof(struct timerequest), MEMF_PUBLIC | MEMF_CLEAR);
	if (!v->Prof.Req)
		return;
	if (OpenDevice((CONST_STRPTR) "timer.device", 0, (struct IORequest *)v->Prof.Req, 0))
	{
		FreeVec(v->Prof.Req);
		v->Prof.Req = 0;
		return;
	}
	v->Prof.Timer = v->Prof.Req->tr_node.io_Device;
	v->Prof.Freq = ML_ReadEClock(v->Prof.Timer, &ev);
	v->Prof.T0 = ticks(v) | 1UL; /* 0.1.87: origen de las horas de slow_note(); nunca 0 */
	v->CoolTicks = v->Prof.Freq / 40; /* 25 ms: un refresco a 50 Hz con margen (COOL_US de VPUPlay) */

	/*
	 * Espera acotada: una segunda peticion que comparte el dispositivo ya abierto (se copia y se le da un puerto
	 * de respuesta; es lo habitual en AmigaOS). Si algo falla, TReq queda NULL y se espera como antes, sin limite.
	 */
	v->TPort = CreateMsgPort();
	if (v->TPort)
	{
		v->TReq = (struct timerequest *)AllocVec(sizeof(struct timerequest), MEMF_PUBLIC | MEMF_CLEAR);
		if (v->TReq)
		{
			*v->TReq = *v->Prof.Req;
			v->TReq->tr_node.io_Message.mn_ReplyPort = v->TPort;
		}
	}
}

/* Libera lo de la espera acotada y cierra timer.device. Se puede llamar varias veces. */
static void prof_free(struct MLVideo *v)
{
	if (v->TReq)
	{
		FreeVec(v->TReq);
		v->TReq = 0;
	}
	if (v->TPort)
	{
		DeleteMsgPort(v->TPort);
		v->TPort = 0;
	}
	if (v->Prof.Req)
	{
		if (v->Prof.Timer)
			CloseDevice((struct IORequest *)v->Prof.Req);
		FreeVec(v->Prof.Req);
		v->Prof.Req = 0;
	}
	v->Prof.Timer = 0;
}

/* Ticks a milisegundos. */
static LONG ms(const struct MLVideo *v, ULONG t)
{
	ULONG per_ms = v->Prof.Freq / 1000;

	return (LONG)(per_ms ? t / per_ms : 0);
}

/* Pone @num en decimal al final de @buf (que ya tiene @n caracteres) y devuelve el nuevo largo. */
static ULONG append_num(char *buf, ULONG n, ULONG num)
{
	char digits[12];
	ULONG nd = 0;

	do
	{
		digits[nd++] = (char)('0' + num % 10);
		num /= 10;
	} while (num && nd < 11);
	while (nd)
		buf[n++] = digits[--nd];
	return n;
}

/* Pone el texto @text al final de @buf (que ya tiene @n caracteres) y devuelve el nuevo largo. */
static ULONG append_str(char *buf, ULONG n, const char *text)
{
	while (*text)
		buf[n++] = *text++;
	return n;
}

/*
 * Escribe un histograma de intervalos entre presentaciones (0.1.57): una linea con la cuenta, el minimo y el maximo,
 * y una por tramo con datos, "tramo desde N ms (veces)". Solo se llama con MLPLUGDEBUG.
 */
static void dump_hist(const ML_Hist *h)
{
	char msg[64];
	static const char head[] = "intervalo entre presentaciones, tramo desde ms:";
	ULONG n, i;

	vc_debug("medida: presentaciones medidas (intervalos)", (LONG)h->count);
	vc_debug("medida: intervalo minimo entre presentaciones (ms)", (LONG)h->min);
	vc_debug("medida: intervalo maximo entre presentaciones (ms)", (LONG)h->max);
	for (i = 0; i < ML_HIST_BINS; i++)
	{
		if (h->bin[i] == 0)
			continue;
		for (n = 0; head[n]; n++)
			msg[n] = head[n];
		msg[n++] = ' ';
		n = append_num(msg, n, ML_HistBinStart((int)i));
		msg[n] = 0;
		vc_debug(msg, (LONG)h->bin[i]);
	}
}

/* 0.1.87 (MEDIDAS.md 12.3): las llamadas lentas: una linea cada una, y cuantas hubo en total. */
static void dump_slow(struct MLVideo *v)
{
	static const char *const names[] = {"?", "VC_OpenSessionTagList", "import_parts", "VC_ImportFrame", "VC_ReleaseFrame",
	                                    "VC_SendPacket", "VC_Poll", "ScrollVPort", "vc_stream_submit"};
	char msg[128];
	ULONG i, n;

	for (i = 0; i < v->Prof.SlowN; i++)
	{
		ULONG id = v->Prof.Slow[i].Id;

		n = append_str(msg, 0, "lenta ");
		n = append_num(msg, n, i + 1);
		n = append_str(msg, n, ", a los ");
		n = append_num(msg, n, (ULONG)ms(v, v->Prof.Slow[i].At));
		n = append_str(msg, n, " ms: ");
		n = append_str(msg, n, names[id <= SC_SUBMIT ? id : 0]);
		n = append_str(msg, n, " n. ");
		n = append_num(msg, n, v->Prof.Slow[i].Arg);
		n = append_str(msg, n, ", duracion (ms)");
		msg[n] = 0;
		vc_debug(msg, ms(v, v->Prof.Slow[i].Dur));
	}
	vc_debug("llamadas lentas (>= 10 ms) en total", (LONG)v->Prof.SlowTotal);
}

/* Escribe lo medido y cierra el reloj. */
static void prof_close(struct MLVideo *v)
{
	if (!v->Prof.Timer)
		return;
	if (!vc_debug_on)
	{
		prof_free(v);
		return;
	}
	vc_debug("medida: reloj E (ticks por segundo)", (LONG)v->Prof.Freq);
	vc_debug("medida: total dentro de MLV_Submit (ms)", ms(v, v->Prof.Submit));
	vc_debug("medida:   copiar trozos a paquetes (ms)", ms(v, v->Prof.Copy));
	vc_debug("medida:   VC_SendPacket (ms)", ms(v, v->Prof.Send));
	vc_debug("medida:   VC_Poll (ms)", ms(v, v->Prof.Poll));
	vc_debug("medida:   mostrar parte, ScrollVPort (ms)", ms(v, v->Prof.Scroll));
	vc_debug("medida:   Wait esperando paquete (ms)", ms(v, v->Prof.Wait));
	vc_debug("medida: paquetes enviados", (LONG)v->Prof.Packets);
	vc_debug("medida: veces sin paquete libre", (LONG)v->Prof.NoPacket);
	vc_debug("medida: llamadas a Wait", (LONG)v->Prof.Waits);
	vc_debug("medida: partes retenidas un refresco antes de liberarlas", (LONG)v->Prof.Held);
	vc_debug("medida: esperas acabadas por el temporizador", (LONG)v->Prof.TimedOut);
	vc_debug("medida: veces que se dio error por falta de paquetes", (LONG)v->Prof.Stalls);
	vc_debug("medida: llamadas a MLV_Service", (LONG)v->Prof.Services);
	vc_debug("medida: imagenes recogidas dentro de MLV_Submit", (LONG)v->Prof.PickSubmit);
	vc_debug("medida: imagenes recogidas dentro de MLV_Service (al avisar el decodificador)", (LONG)v->Prof.PickService);
	dump_hist(&v->Prof.ShowHist);
	dump_slow(v);
	prof_free(v);
}

/* ---- Imagenes y sucesos ------------------------------------------------------------------- */

/*
 * 0.1.145: devolver una parte al decodificador. Con la pantalla de video detras no se hace (el decodificador la rellenaria por DMA en una
 * VRAM que ya es del Workbench): se anota y se hace al volver (resume_front). Las partes de la importacion inicial no pasan por aqui.
 */
static void release_part(struct MLVideo *v, ULONG k)
{
	if (!vc_screen_is_front(v))
	{
		v->HeldRel[k] = TRUE;
		return;
	}
	VC_ReleaseFrame(v->Session, v->Parts[k]);
}

/*
 * Importa las partes de la pantalla (v->NumParts) como fotogramas de salida.
 * Devuelve 1 si ya estan, 0 si la biblioteca aun no deja importar (la primera
 * parte da NULL: se reintenta mas tarde) y -1 si falla a medias (v->Error).
 */
static int import_parts_run(struct MLVideo *v, const char *when)
{
	ULONG i;
	ULONG tc;

	for (i = 0; i < v->NumParts; i++)
	{
		tc = now(v);
		v->Parts[i] = VC_ImportFrame(v->Session, VCS_Output, (UBYTE *)v->BitMapMemory + vc_screen_part_offset(v, i));
		slow_note(v, SC_IMPORT, i, tc);
		if (!v->Parts[i])
		{
			vc_say(when, (LONG)i); /* diagnostico: parte que no se deja importar */
			if (i == 0)
				return 0;
			v->Error = MLERR_NOMEM;
			return -1;
		}
		v->Parts[i]->UserData = (APTR)i;
		if (i != 0)
		{
			tc = now(v);
			VC_ReleaseFrame(v->Session, v->Parts[i]); /* las demas a rellenar; la 0 esta a la vista */
			slow_note(v, SC_RELEASE, i, tc);
		}
	}
	v->Shown = 0;
	v->PartsImported = TRUE;
	vc_screen_show_part(v, 0);
	return 1;
}

/* 0.1.87: import_parts_run() cronometrada entera */
static int import_parts(struct MLVideo *v, const char *when)
{
	ULONG t = now(v);
	int r = import_parts_run(v, when);

	slow_note(v, SC_IMPALL, 0, t);
	return r;
}

/*
 * Libera las partes que dejaron la pantalla hace un refresco: ya no las lee el barrido y el decodificador puede
 * rellenarlas. (Si no hay reloj, present() no retiene nada y esto no encuentra ninguna.)
 */
static void release_cooled(struct MLVideo *v)
{
	ULONG k, t = 0, have_t = 0;

	if (v->Pacing)
		return; /* 0.1.94: con la cola de presentacion las partes se liberan en el pulso (vc_stream_pulse), no por tiempo */
	for (k = 0; k < v->NumParts; k++)
	{
		if (!v->Cooling[k])
			continue;
		if (!have_t)
		{
			t = ticks(v);
			have_t = 1;
		}
		if ((LONG)(t - v->FreeAt[k]) >= 0)
		{
			ULONG tc = now(v);

			v->Cooling[k] = FALSE;
			release_part(v, k);
			slow_note(v, SC_RELEASE, k, tc);
		}
	}
}

/*
 * Un fotograma ya decodificado en una parte: se muestra. La parte que se oculta NO se libera ya (0.1.54): ScrollVPort
 * espera al borrado vertical y la tarjeta cambia la direccion de inicio en el cuadro siguiente, de modo que el barrido
 * todavia puede estar leyendo la parte que se acaba de ocultar. Si el decodificador la rellenara ya, se veria a medias
 * (tearing). Como hace VPUPlay (libreria de videocodec): se retiene hasta pasado un refresco (CoolTicks) desde que
 * volvio ScrollVPort, y release_cooled() la libera entonces.
 */
static void present_now(struct MLVideo *v, ULONG part)
{
	ULONG old = v->Shown;

	if (part >= v->NumParts)
		return;
	v->Presented = TRUE;                           /* 0.1.226: desde aqui el cuadro de estado ya no se dibuja (vc_screen_status) */
	{
		ULONG t = now(v), ts;
		BOOL ok;

		/* 0.1.57: intervalo desde la presentacion anterior (solo con MLPLUGDEBUG; sin ella t vale 0 y no se anota) */
		if (vc_debug_on && t != 0)
		{
			if (v->Prof.HaveShow)
				ML_HistAdd(&v->Prof.ShowHist, (unsigned long)ms(v, t - v->Prof.LastShow));
			v->Prof.LastShow = t;
			v->Prof.HaveShow = TRUE;
		}
		if (v->Ov.On)
		{
			/* 0.1.227 (API 1.23): el overlay de estadisticas sobre la parte que se va a mostrar; se cronometra aparte (Stats.Overlay*) */
			ULONG to = ticks(v);

			vc_screen_overlay(v, part);
			if (to != 0)
			{
				ULONG ous = ticks_to_us(v, ticks(v) - to, &ok);

				if (ok)
				{
					v->Stats.OverlayCount++;
					v->Stats.OverlaySumUs += ous;
					if (ous > v->Stats.OverlayMaxUs)
						v->Stats.OverlayMaxUs = ous;
				}
			}
		}
		if (v->Wn.On)
			vc_screen_warn(v, part);                   /* 0.3.1 (API 1.29): el aviso de mala conexion, tras el overlay */
		ts = ticks(v); /* 0.1.84 (L1b): tiempo de mostrar, siempre (no solo con MLPLUGDEBUG) */
		vc_screen_show_part(v, part);
		v->Prof.Scroll += now(v) - t;
		slow_note(v, SC_SHOW, part, t);
		if (ts != 0)
		{
			ULONG us = ticks_to_us(v, ticks(v) - ts, &ok);

			if (ok)
			{
				v->Stats.PresentSumUs += us;
				if (us > v->Stats.PresentMaxUs)
					v->Stats.PresentMaxUs = us;
			}
		}
	}
	if (part != old)
	{
		if (v->Pacing)
		{
			/* 0.1.94: el cambio se ve en el refresco siguiente (PACING.md 2): la parte vieja se libera en el pulso que sigue a este */
			v->Cooling[old] = TRUE;
			v->FreeAt[old] = v->Pacer.Pulses + 1;
			v->Prof.Held++;
		}
		else if (v->CoolTicks)
		{
			v->Cooling[old] = TRUE;
			v->FreeAt[old] = ticks(v) + v->CoolTicks;
			v->Prof.Held++;
		}
		else
		{
			ULONG tc = now(v);

			release_part(v, old); /* sin reloj: como antes, al instante */
			slow_note(v, SC_RELEASE, old, tc);
		}
	}
	v->Shown = part;
	v->Stats.FramesShown++;
}

/*
 * Una imagen sale del decodificador. Sin MLVA_Pacing se muestra al momento (como siempre, FLUJO.md 7.11). Con ella la
 * decide vc_pacer.h: la primera de cada intervalo entre dos pulsos va al momento; las que sobran esperan al pulso siguiente (una sola
 * plaza: si llega otra, se tira la vieja y su parte vuelve al decodificador).
 */
static void present(struct MLVideo *v, struct VCFrame *frame)
{
	ULONG part = (ULONG)frame->UserData;
	int dropped, r;

	if (part >= v->NumParts)
		return;
	if (!vc_screen_is_front(v))
	{
		/* 0.1.145: pantalla detras: ni se muestra ni se libera. La imagen anterior que esperaba (si hay) se libera al volver. */
		if (v->PendPart >= 0 && (ULONG)v->PendPart != part)
			v->HeldRel[v->PendPart] = TRUE;
		v->PendPart = (LONG)part;
		v->HiddenFrames++;
		return;
	}
	if (!v->Pacing)
	{
		present_now(v, part);
		return;
	}
	if (part >= v->NumParts)
		return;
	r = vcp_arrive(&v->Pacer, (int)part, &dropped);
	if (r == VCP_NOW)
	{
		present_now(v, part);
		return;
	}
	if (r == VCP_QUEUED_DROP)
	{
		release_part(v, (ULONG)dropped); /* nunca se vio: el decodificador puede rellenarla */
		v->Stats.PacedDropped++;
	}
	v->ReadyAt = ticks(v);
}

/*
 * MLV_Pulse (API 1.10): ha empezado un refresco. Se liberan las partes que ya dejaron de verse, se abre un intervalo
 * nuevo y, si hay una imagen esperando, se presenta YA (se verÃ¡ en el refresco siguiente). Desde la tarea que abrio el flujo.
 */
void vc_stream_pulse(struct MLVideo *v)
{
	ULONG k;
	int part;

	if (!v->Pacing || !v->Session)
		return;
	part = vcp_pulse(&v->Pacer);
	for (k = 0; k < v->NumParts; k++)
	{
		if (v->Cooling[k] && (LONG)(v->Pacer.Pulses - v->FreeAt[k]) >= 0)
		{
			ULONG tc = now(v);

			v->Cooling[k] = FALSE;
			release_part(v, k);
			slow_note(v, SC_RELEASE, k, tc);
		}
	}
	if (part >= 0)
	{
		ULONG t = ticks(v);
		BOOL ok;

		if (t != 0 && v->ReadyAt != 0)
		{
			ULONG us = ticks_to_us(v, t - v->ReadyAt, &ok);

			if (ok)
			{
				v->Stats.PacedWaitSumUs += us;
				if (us > v->Stats.PacedWaitMaxUs)
					v->Stats.PacedWaitMaxUs = us;
			}
		}
		v->Stats.PacedDeferred++;
		present_now(v, (ULONG)part);
	}
}

/*
 * Apaga la cola en marcha (MLV_SetAttrsTagList con MLVA_Pacing = FALSE): el programa lo pide si no consigue dar los pulsos. Se presenta la imagen
 * que espera y las partes retenidas pasan al plazo normal de CoolTicks (sus FreeAt eran numeros de pulso).
 */
void vc_stream_pacing_off(struct MLVideo *v)
{
	ULONG k, t;
	int part;

	if (!v->Pacing)
		return;
	part = v->Pacer.Ready;
	v->Pacer.Ready = -1;
	v->Pacing = FALSE;
	t = ticks(v);
	for (k = 0; k < v->NumParts; k++)
		if (v->Cooling[k])
			v->FreeAt[k] = t + v->CoolTicks;
	if (part >= 0)
		present_now(v, (ULONG)part);
}

/* El llamador (vc_plugin.c) ya comprobo que hay 4 partes de pantalla (PACING.md 5). */
void vc_stream_pacing_on(struct MLVideo *v)
{
	vcp_init(&v->Pacer);
	v->ReadyAt = 0;
	v->Pacing = TRUE;
}

/*
 * 0.1.145: la pantalla de video volvio al frente. Se muestra la ultima imagen retenida (queda a la vista una imagen vieja unos
 * milisegundos, hasta la primera nueva) y se devuelven al decodificador las partes cuya liberacion se aplazo. Solo mira Intuition si hay algo aplazado.
 */
static void resume_front(struct MLVideo *v)
{
	ULONG k;
	BOOL any = v->PendPart >= 0;
	LONG pend;

	for (k = 0; k < v->NumParts; k++)
		if (v->HeldRel[k])
			any = TRUE;
	if (!any || !vc_screen_is_front(v))
		return;
	pend = v->PendPart;
	v->PendPart = -1;
	if (pend >= 0)
		present(v, v->Parts[pend]);
	for (k = 0; k < v->NumParts; k++)
		if (v->HeldRel[k])
		{
			ULONG tc = now(v);

			v->HeldRel[k] = FALSE;
			VC_ReleaseFrame(v->Session, v->Parts[k]);
			slow_note(v, SC_RELEASE, k, tc);
		}
}

/* Atiende todo lo que la sesion tenga pendiente. */
static void pump(struct MLVideo *v)
{
	struct VCItem it;
	ULONG t;
	LONG got;

	release_cooled(v);
	resume_front(v);
	for (;;)
	{
		t = now(v);
		got = VC_Poll(v->Session, &it);
		v->Prof.Poll += now(v) - t;
		slow_note(v, SC_POLL, 0, t);
		if (!got)
			break;
		switch (it.Type)
		{
		case VCIT_PacketReturned:
			if (v->NumFree < MAX_PACKETS)
				v->FreePackets[v->NumFree++] = it.u.Packet;
			break;
		case VCIT_Frame:
			if (v->InService)
				v->Prof.PickService++;
			else
				v->Prof.PickSubmit++;
			sub_pop(v); /* L1b: tiempo desde que entro el fotograma */
			present(v, it.u.Frame); /* en cuanto sale del decodificador: sin colchon ni reloj propio (FLUJO.md 7.11) */
			break;
		case VCIT_Event:
			if (it.u.Event.Event == VCEV_StreamInfo)
			{
				v->Stats.Width = (ULONG)it.u.Event.Stream.Crop.Width;
				v->Stats.Height = (ULONG)it.u.Event.Stream.Crop.Height;
				vc_debug("VCEV_StreamInfo recibido, ancho", (LONG)v->Stats.Width);
				if (!v->PartsImported) /* un cambio de forma posterior no se atiende todavia */
					import_parts(v, "importar tras StreamInfo: falla la parte");
			}
			else if (it.u.Event.Event == VCEV_Error && !v->Error)
			{
				vc_say("VCEV_Error de la sesion, estado", (LONG)it.u.Event.Status);
				v->Error = vc_error_to_ml(it.u.Event.Status);
			}
			break;
		default:
			break; /* VCIT_FrameReturned y VCIT_Packet no ocurren en un decodificador */
		}
	}
}

/* ---- Abrir y cerrar ---------------------------------------------------------------------------- */

LONG vc_stream_open(struct MLVideo *v)
{
	LONG vcerr = 0;
	struct TagItem tags[16] = {{VCA_Codec, VCC_H264},
	                           {VCA_Kind, VCK_Decoder},
	                           {VCA_OutputFormat, 0},
	                           {VCA_OutputWidth, 0},
	                           {VCA_OutputHeight, 0},
	                           {VCA_OutputPitch, 0},
	                           {VCA_KeepAspect, TRUE},
	                           {VCA_SigMask, 0},
	                           {VCA_ErrorPtr, 0}};
	ULONG nt = 9;

	tags[0].ti_Data = v->Codec == MLCODEC_H265 ? VCC_H265 : VCC_H264;   /* 0.3.41 */
	tags[2].ti_Data = v->OutFormat;
	tags[3].ti_Data = v->PartWidth;
	tags[4].ti_Data = v->PartHeight;
	tags[5].ti_Data = v->BytesPerRow;
	tags[8].ti_Data = (ULONG)&vcerr;
	/* 0.1.85: opciones de prueba (MLPLUGOPT, MEDIDAS.md 10.3); sin ellas la sesion se abre como siempre */
	if (v->Opt.Framed)
	{
		tags[nt].ti_Tag = VCA_Framed;
		tags[nt++].ti_Data = TRUE;
		tags[nt].ti_Tag = VCA_FrameRateNum;
		tags[nt++].ti_Data = v->Fps ? v->Fps : 60;
		tags[nt].ti_Tag = VCA_FrameRateDen;
		tags[nt++].ti_Data = 1;
	}
	if (v->Opt.InCount)
	{
		tags[nt].ti_Tag = VCA_InputCount;
		tags[nt++].ti_Data = v->Opt.InCount;
	}
	if (v->Opt.InSizeKiB)
	{
		tags[nt].ti_Tag = VCA_InputSize;
		tags[nt++].ti_Data = v->Opt.InSizeKiB * 1024UL;
	}
	tags[nt].ti_Tag = TAG_DONE;
	tags[nt].ti_Data = 0;

	prof_open(v);
	v->PendPart = -1;
	v->SigBit = AllocSignal(-1);
	if (v->SigBit < 0)
		return MLERR_NOMEM;
	vc_say("senal de videocodec (AllocSignal)", (LONG)v->SigBit); /* 0.1.284: diagnostico */
	tags[7].ti_Data = 1UL << v->SigBit;

	{
		ULONG to = now(v);

		v->Session = VC_OpenSessionTagList(tags);
		slow_note(v, SC_OPEN, 0, to);
	}
	if (!v->Session)
	{
		vc_say("videocodec.library rechaza la sesion (VCERR)", vcerr);
		return vc_error_to_ml(vcerr ? vcerr : VCERR_NOBACKEND);
	}
	/* Como en el ejemplo 2 de videocodec.h: se intenta importar ya; si aun no deja, se hara con VCEV_StreamInfo. */
	if (import_parts(v, "importar justo tras abrir: falla la parte") < 0)
		return v->Error;
	return ML_OK;
}

static void dump_parts(struct MLVideo *v, const char *why);
static void sps_report(const struct MLVideo *v); /* 0.1.88 */

void vc_stream_close(struct MLVideo *v)
{
	sps_report(v); /* 0.1.88: el SPS se escribe aqui, no con el primer fotograma */
	vc_debug("pantalla detras: veces que fue al fondo", (LONG)v->HideCount);
	vc_debug("pantalla detras: unidades descartadas", (LONG)v->HiddenUnits);
	vc_debug("pantalla detras: imagenes retenidas sin mostrar", (LONG)v->HiddenFrames);
	dump_parts(v, "estado al cerrar, fotogramas mostrados");
	prof_close(v);
	/* Primero la sesion: tiene fotogramas importados que apuntan a la pantalla. */
	if (v->Session)
	{
		VC_CloseSession(v->Session);
		v->Session = 0;
	}
	if (v->SigBit >= 0)
	{
		FreeSignal(v->SigBit);
		v->SigBit = -1;
	}
}

/* ---- Enviar ---------------------------------------------------------------------------------------- */

/*
 * Milisegundos hasta que venza la primera parte retenida; 0 si no hay ninguna (o no hay reloj). Se redondea hacia
 * arriba y nunca es menos de 1: una espera de 0 volveria a dar vueltas sin dormir.
 */
static ULONG cooling_wait_ms(struct MLVideo *v)
{
	ULONG k, t, per_ms = v->Prof.Freq / 1000, best = 0;
	BOOL found = FALSE;

	if (v->Pacing || !v->CoolTicks || !per_ms)
		return 0; /* con la cola de presentacion no hay plazos: lo libera el pulso */
	t = ticks(v);
	for (k = 0; k < v->NumParts; k++)
	{
		LONG left;

		if (!v->Cooling[k])
			continue;
		left = (LONG)(v->FreeAt[k] - t);
		if (left < 0)
			left = 0;
		if (!found || (ULONG)left < best)
		{
			best = (ULONG)left;
			found = TRUE;
		}
	}
	return found ? best / per_ms + 1 : 0;
}

/*
 * Una espera con tope. Despierta por: una senal de videocodec.library, un Ctrl-C, o el temporizador. El tope es lo
 * que falta para que venza la primera parte retenida (asi release_cooled() la suelta a tiempo) o, si no hay ninguna,
 * IDLE_WAIT_MS (para que take_packet() pueda vigilar MAX_STALL_MS). Devuelve las senales de @mask que llegaron
 * (0 si fue el temporizador). Sin temporizador espera sin limite, como la 0.1.54.
 *
 * Este era el fallo de la 0.1.54 a 60 fps: Wait() sin tope con todas las partes ocupadas o retenidas; nadie
 * despertaba para soltar la retenida, y el decodificador no devolvia paquetes por no tener parte libre.
 */
static ULONG wait_event(struct MLVideo *v)
{
	ULONG mask = (1UL << v->SigBit) | SIGBREAKF_CTRL_C;
	ULONG tbit, got, ms;

	if (!v->TReq || !v->TPort)
		return Wait(mask);
	ms = cooling_wait_ms(v);
	if (!ms)
		ms = IDLE_WAIT_MS;
	tbit = 1UL << v->TPort->mp_SigBit;
	v->TReq->tr_node.io_Command = TR_ADDREQUEST;
	v->TReq->tr_time.tv_secs = ms / 1000;
	v->TReq->tr_time.tv_micro = (ms % 1000) * 1000;
	SendIO((struct IORequest *)v->TReq);
	got = Wait(mask | tbit);
	if (!(got & tbit))
		AbortIO((struct IORequest *)v->TReq);
	WaitIO((struct IORequest *)v->TReq); /* la peticion siempre se recoge: no queda ninguna en el aire */
	SetSignal(0, tbit);                  /* y se borra la senal por si llego a la vez */
	if (!(got & mask))
		v->Prof.TimedOut++;
	return got & mask;
}

/* Estado de cada parte al registro (solo con MLPLUGDEBUG): 0 en manos del decodificador, 1 a la vista, 2 retenida. */
static void dump_parts(struct MLVideo *v, const char *why)
{
	ULONG k;

	if (!vc_debug_on)
		return;
	vc_debug(why, (LONG)v->Stats.FramesShown);
	for (k = 0; k < v->NumParts; k++)
		vc_debug("   parte (numero) y su estado 0=decodificador 1=vista 2=retenida: numero*10+estado",
		         (LONG)(k * 10 + (k == v->Shown ? 1 : v->Cooling[k] ? 2 : 0)));
	vc_debug("   paquetes libres", (LONG)v->NumFree);
}

/* Un paquete de entrada libre; si no hay, espera a que la biblioteca devuelva uno. NULL si hay que parar. */
static struct VCPacket *take_packet(struct MLVideo *v)
{
	ULONG t_start = 0;
	BOOL have_clock = v->Prof.Timer != 0;

	if (!v->NumFree)
	{
		v->Prof.NoPacket++;
		if (have_clock)
			t_start = ticks(v);
	}
	while (!v->NumFree)
	{
		ULONG got, t;

		pump(v);
		if (v->NumFree || v->Error)
			break;
		t = now(v);
		got = wait_event(v);
		v->Prof.Wait += now(v) - t;
		v->Prof.Waits++;
		if (got & SIGBREAKF_CTRL_C)
		{
			Signal(FindTask(0), SIGBREAKF_CTRL_C); /* se lo dejamos al programa */
			v->Error = MLERR_BADSTATE;
			break;
		}
		/*
		 * Sin paquetes durante MAX_STALL_MS: el decodificador no avanza (por ejemplo, sin parte libre). Mejor un
		 * error con el estado al registro que una tarea parada para siempre; el programa cierra con normalidad.
		 */
		if (have_clock && (LONG)(ticks(v) - t_start) > (LONG)(v->Prof.Freq / 1000 * MAX_STALL_MS))
		{
			v->Prof.Stalls++;
			vc_say("sin paquetes libres durante MAX_STALL_MS; fotogramas mostrados", (LONG)v->Stats.FramesShown);
			dump_parts(v, "estado al atascarse, fotogramas mostrados");
			v->Error = MLERR_TRANSPORT;
			break;
		}
	}
	if (v->Error || !v->NumFree)
		return 0;
	return v->FreePackets[--v->NumFree];
}

/* Copia @length bytes a paquetes de entrada y los envia. La marca de fotograma clave va en el primero. */
static BOOL send_bytes(struct MLVideo *v, const UBYTE *data, ULONG length, BOOL key_start, BOOL unit_start, BOOL unit_end)
{
	while (length)
	{
		struct VCPacket *pk = take_packet(v);
		ULONG n, t;
		LONG rc;

		if (!pk)
		{
			vc_say("send_bytes: sin paquete libre (take_packet devolvio NULL); error pendiente", (LONG)v->Error); /* 0.1.280: diagnostico */
			return FALSE;
		}
		n = length < pk->Capacity ? length : pk->Capacity;
		t = now(v);
		CopyMem((APTR)data, pk->Data, n);
		v->Prof.Copy += now(v) - t;
		pk->Length = n;
		pk->Pts = VC_TIME_UNKNOWN;
		pk->Flags = key_start ? VCPF_KeyFrame : 0;
		if (v->Opt.Framed) /* 0.1.85 (FRAMED): el primer paquete del fotograma lleva FrameStart y el ultimo FrameEnd */
		{
			if (unit_start)
				pk->Flags |= VCPF_FrameStart;
			if (unit_end && n == length)
				pk->Flags |= VCPF_FrameEnd;
		}
		t = now(v);
		rc = VC_SendPacket(v->Session, pk);
		v->Prof.Send += now(v) - t;
		slow_note(v, SC_SEND, v->Prof.Packets, t);
		v->Prof.Packets++;
		if (rc < 0)
		{
			v->FreePackets[v->NumFree++] = pk; /* sigue siendo nuestro */
			v->Error = vc_error_to_ml(rc);
			vc_say("VC_SendPacket fallo: codigo de videocodec.library", rc); /* 0.1.280: diagnostico: el -7 no decia por que */
			vc_say("   paquetes enviados antes de fallar", (LONG)(v->Prof.Packets - 1));
			vc_say("   bytes de este paquete", (LONG)n);
			vc_diag_fail(); /* 0.1.331 (TEMPORAL): solo con MLPLUGDEBUG y solo tras el fallo */
			return FALSE;
		}
		data += n;
		length -= n;
		key_start = FALSE;
		unit_start = FALSE;
	}
	return TRUE;
}

/*
 * Fin del flujo: un paquete vacio con la marca VCPF_EndOfStream hace que el
 * decodificador saque lo que lleva dentro (VC_Flush() seria al reves: lo
 * tira). Si la biblioteca no lo admite no es un fallo: solo se pierden las
 * ultimas imagenes, que el decodificador retiene.
 */
static void send_end_of_stream(struct MLVideo *v)
{
	struct VCPacket *pk = take_packet(v);

	if (!pk)
		return;
	pk->Length = 0;
	pk->Pts = VC_TIME_UNKNOWN;
	pk->Flags = VCPF_EndOfStream;
	if (VC_SendPacket(v->Session, pk) < 0)
		v->FreePackets[v->NumFree++] = pk; /* sigue siendo nuestro */
	else
		v->Prof.Packets++;
}

/*
 * 0.1.85 (MEDIDAS.md 10.3): el SPS del servidor. La primera vez se lee y se guarda (0.1.88: se escribe al cerrar) lo que trae sobre la cola del
 * decodificador. Con SPSFIX se reescribe en @fixed y *@out apunta alli; si no se puede (o no hay SPSFIX), *@out sigue
 * siendo el original. Devuelve el largo de lo que hay que enviar.
 */
#define SPS_BUF 160
static ULONG sps_buffer(struct MLVideo *v, const UBYTE *data, ULONG length, UBYTE *fixed, const UBYTE **out)
{
	ULONG n;

	*out = data;
	/* 0.3.41: el analizador y el reescritor son de H.264; el SPS de H.265 tiene otra sintaxis y se envia tal cual (sin SPSFIX en H.265) */
	if (v->Codec != MLCODEC_H264)
		return length;
	/* 0.1.88: aqui NO se escribe nada (corre con el primer fotograma); se guarda y vc_stream_close() lo escribe */
	if (!v->SpsLogged)
	{
		v->SpsLogged = 1;
		v->SpsLen = length;
		v->SpsRead = vc_sps_read(data, length, &v->SpsSeen) ? 1 : 2;
	}
	if (!v->Opt.SpsFix)
		return length;
	n = vc_sps_patch(data, length, fixed, SPS_BUF, 0);
	if (!n)
	{
		if (v->SpsLogged < 2)
			v->SpsFix = 2;
		v->SpsLogged = 2;
		return length;
	}
	if (v->SpsLogged < 2)
	{
		v->SpsFix = 1;
		v->SpsFixLen = n;
	}
	v->SpsLogged = 2;
	*out = fixed;
	return n;
}

/* 0.1.88: escribe lo que sps_buffer() guardo (las mismas lineas de la 0.1.85); solo al cerrar el flujo. */
static void sps_report(const struct MLVideo *v)
{
	if (v->SpsRead == 1)
	{
		vc_say("SPS del servidor: max_num_ref_frames", v->SpsSeen.MaxNumRefFrames);
		vc_say("SPS del servidor: bitstream_restriction (0 no, 1 si)", v->SpsSeen.HasRestriction);
		vc_say("SPS del servidor: max_num_reorder_frames (-1 sin dato)", v->SpsSeen.NumReorder);
		vc_say("SPS del servidor: max_dec_frame_buffering (-1 sin dato)", v->SpsSeen.MaxDecBuffering);
		vc_say("SPS del servidor: rango completo (0 no, 1 si)", v->SpsSeen.FullRange);
	}
	else if (v->SpsRead == 2)
		vc_say("SPS del servidor: no se pudo leer, bytes", (LONG)v->SpsLen);
	if (v->SpsFix == 1)
		vc_say("SPSFIX: SPS reescrito, bytes", (LONG)v->SpsFixLen);
	else if (v->SpsFix == 2)
		vc_say("SPSFIX: SPS no reconocido, se envia sin tocar, bytes", (LONG)v->SpsLen);
}

static LONG submit_run(struct MLVideo *v, const struct MLVideoUnit *unit)
{
	const struct MLVideoBuffer *b;
	BOOL key = unit->FrameType == MLVFT_Key;
	ULONG t_submit = now(v);

	if (!v->Session)
		return MLERR_BADSTATE;
	pump(v);
	if (v->Error)
		return v->Error;

	/*
	 * 0.1.145: con la pantalla de video detras no se envia nada: el decodificador no tiene partes libres (se retienen), y esperar a que devuelva
	 * paquetes acabaria en MAX_STALL_MS con un error. Se descartan las unidades y al volver el primer delta recibe MLERR_NEEDKEYFRAME: el
	 * nucleo pide un fotograma clave una vez (session.c) y descarta los delta hasta que llegue.
	 */
	if (!vc_screen_is_front(v))
	{
		if (!v->WasHidden)
		{
			v->WasHidden = TRUE;
			v->HideCount++;
			vc_debug("pantalla de video detras: no se muestra ni se envia, imagenes retenidas hasta ahora", (LONG)v->HiddenFrames);
		}
		if (unit->Buffers)
		{
			v->NeedKey = TRUE;
			v->HiddenUnits++;
		}
		v->Prof.Submit += now(v) - t_submit;
		return ML_OK;
	}
	if (v->WasHidden)
	{
		v->WasHidden = FALSE;
		vc_debug("pantalla de video delante otra vez, unidades descartadas hasta ahora", (LONG)v->HiddenUnits);
	}
	if (v->NeedKey && unit->Buffers && unit->FrameType != MLVFT_Flush)
	{
		if (unit->FrameType != MLVFT_Key)
		{
			v->Prof.Submit += now(v) - t_submit;
			return MLERR_NEEDKEYFRAME;
		}
		v->NeedKey = FALSE;
	}

	if (unit->FrameType == MLVFT_Flush)
	{
		send_end_of_stream(v);
		pump(v);
		v->Prof.Submit += now(v) - t_submit;
		return v->Error ? v->Error : ML_OK;
	}

	if (unit->Buffers)
		sub_push(v, ticks(v)); /* L1b: hora de entrada, antes de enviar los trozos */
	/* Sin trozos = solo atender: asi el programa deja acabar lo que queda al final del flujo. */
	for (b = unit->Buffers; b; b = b->Next)
	{
		const UBYTE *data = b->Data;
		ULONG length = b->Length;
		UBYTE fixed[SPS_BUF];

		if (b->Type == MLVBT_SPS)
			length = sps_buffer(v, b->Data, b->Length, fixed, &data);
		if (!send_bytes(v, data, length, key, b == unit->Buffers, b->Next == NULL))
			return v->Error ? v->Error : MLERR_TRANSPORT;
		key = FALSE;
	}
	if (unit->Buffers)
		v->Stats.UnitsSubmitted++;
	pump(v);
	v->Prof.Submit += now(v) - t_submit;
	return v->Error ? v->Error : ML_OK;
}

/* 0.1.87: submit_run() cronometrada entera (MEDIDAS.md 12) */
LONG vc_stream_submit(struct MLVideo *v, const struct MLVideoUnit *unit)
{
	ULONG t = now(v);
	LONG r = submit_run(v, unit);

	slow_note(v, SC_SUBMIT, 0, t);
	return r;
}

/*
 * MLV_Service (API 1.4, FLUJO.md 7.11): el programa la llama cuando salta la senal del plugin (MLVA_SigMask, la de
 * videocodec.library al terminar una imagen) o vence el plazo de *@next_ms. Recoge lo que haya y lo muestra YA, igual
 * que hace pump() dentro de MLV_Submit; asi una imagen decodificada no espera a que llegue otro fotograma de la red.
 * *@next_ms: ms hasta que venza la primera parte retenida (hay que soltarla a tiempo), 0 si no hay ninguna.
 */
LONG vc_stream_service(struct MLVideo *v, ULONG *next_ms)
{
	ULONG t = now(v);

	if (!v->Session)
		return MLERR_BADSTATE;
	v->Prof.Services++;
	v->InService = TRUE;
	pump(v);
	v->InService = FALSE;
	*next_ms = cooling_wait_ms(v);
	v->Prof.Submit += now(v) - t;
	return v->Error ? v->Error : ML_OK;
}

/* La mascara de senal de la sesion (MLVA_SigMask); 0 si no hay. */
ULONG vc_stream_sigmask(const struct MLVideo *v)
{
	return v->SigBit >= 0 ? 1UL << v->SigBit : 0;
}

/* 0.3.5 (C1): las senales que reserva el codigo del plugin en la tarea que lo abre: la de videocodec.library (SigBit) y el puerto de la espera
 * acotada (TPort). Lo que gaste videocodec.library por dentro NO se cuenta (con la 0.2.0 se midio 3 en total para el vídeo). */
ULONG vc_stream_sigcount(const struct MLVideo *v)
{
	return (ULONG)((v->SigBit >= 0 ? 1 : 0) + (v->TPort ? 1 : 0));
}
