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
 * vc_screen.c - la pantalla de videocodec.mlplug.
 *
 * La pantalla es un bitmap de 16 bits (o de 32, MLVA_Depth desde la API 1.6) v->NumParts (3 o 4) veces mas alto que la imagen
 * (cuatro desde la 0.1.55, tres antes): las "partes" una encima de otra en la
 * memoria de video. El decodificador escribe cada fotograma en una parte por
 * DMA; mientras una esta a la vista, el hardware rellena las otras (las que
 * acaban de dejar la vista se retienen antes, ver vc_stream.c). Mostrar un fotograma es desplazar la
 * vista a su parte (ScrollVPort), no copiar nada.
 * (Ejemplo 2 de libraries/videocodec.h.)
 *
 * El modo se busca con graphics.library (NextDisplayInfo, GetDisplayInfoData)
 * y la pantalla se abre con intuition.library y SA_DisplayID, como cualquier
 * programa de Amiga. Picasso96API.library solo se usa para leer el formato y
 * la direccion del bitmap. (La busqueda y la apertura de pantalla de
 * Picasso96API no dieron ningun modo en la maquina de pruebas, aunque
 * Preferencias de Pantalla los lista.)
 *
 * Requisitos que comprueba el VideoCore (developer-guide.md, 2.2): ancho
 * multiplo de 32, alto par, direccion alineada a 4, bitmap que no se mueve
 * mientras esta importado y a la vista.
 *
 * Ademas se abre una ventana sin borde que cubre la pantalla: es de donde el
 * plugin de entrada leera teclado y raton (MLVA_Window).
 *
 * 0.1.150, cuadricula 2x2 (v->Grid): las 4 partes no se apilan en vertical (a 1080p 4 x 1080 = 4320 filas supera MaxRasterHeight 4096 y el
 * bitmap no cabe en la memoria de video) sino en cuadricula 2x2: pantalla de 2 anchos por 2 altos (3840x2160), parte k en la columna k%2 y la
 * fila k/2, y mostrarla es desplazar la vista en X y en Y (RxOffset, RyOffset, ScrollVPort). Probado con MLSBuf 0.9 y con la 0.1.150.
 * 0.1.151: sin MLPLUGOPT, si no hay modo con sitio para 4 partes apiladas se prueba la cuadricula antes de bajar a 3 partes apiladas; si la
 * pantalla de la cuadricula no abre (memoria), se vuelve a 3 apiladas.
 *
 * SIN PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <graphics/gfx.h>
#include <graphics/displayinfo.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/intuitionbase.h>
#include <proto/exec.h>

#include "vc_internal.h"

/* Una parte mide el flujo, con el ancho a multiplo de 32 y el alto par. */
static void part_size(struct MLVideo *v)
{
	v->PartWidth = (v->StreamWidth + 31) & ~31UL;
	v->PartHeight = v->StreamHeight & ~1UL;
}

/* Tamano de la pantalla que se pide: partes apiladas, o con GRID dos anchos por dos altos. */
static ULONG screen_width(const struct MLVideo *v)
{
	return v->Grid ? v->PartWidth * 2 : v->PartWidth;
}

static ULONG screen_height(const struct MLVideo *v)
{
	return v->Grid ? v->PartHeight * 2 : v->PartHeight * v->NumParts;
}

/* TRUE si el texto @s contiene @what. */
static BOOL contains(const UBYTE *s, const char *what)
{
	ULONG i, j;

	for (i = 0; s[i]; i++)
	{
		for (j = 0; what[j] && s[i + j] == (UBYTE)what[j]; j++)
			;
		if (!what[j])
			return TRUE;
	}
	return FALSE;
}

/*
 * Busca entre todos los modos de pantalla el de v->Depth bits (16 o 32) que mejor encaje:
 * el de tamano nominal igual al de una parte, y si no el menor que lo
 * contenga; en empate, el que se llame "... PC" (R5G6B5 little-endian, que es
 * lo que escribe VCF_RGB16). Devuelve su ModeID o INVALID_ID.
 */
/* Cuantos modos descartados se recuerdan al buscar uno de 32 bits (los de 24 y 32 bits dicen lo mismo en MaxDepth). */
#define MAX_SKIP 24

/* Profundidad que se espera en DimensionInfo.MaxDepth. Esa cifra es log2(numero de colores) (NDK, graphics/displayinfo.h),
 * asi que los modos de color verdadero, de 24 y de 32 bits por pixel (el byte A no cuenta), dicen 24 (visto en la
 * prueba del 18.11.2026, 0.1.74). El formato exacto de cada modo se pide a Picasso96 (P96IDA_RGBFORMAT) en find_mode. */
static ULONG mode_depth(const struct MLVideo *v)
{
	return v->Depth == 32 ? 24 : v->Depth;
}

static ULONG find_mode(struct MLVideo *v, BOOL *name_is_pc, const ULONG *skip, ULONG nskip)
{
	ULONG id = INVALID_ID, best = INVALID_ID, best_score = 0xFFFFFFFFUL;
	ULONG visited = 0;

	*name_is_pc = FALSE;
	while ((id = NextDisplayInfo(id)) != INVALID_ID)
	{
		struct DimensionInfo dim;
		struct NameInfo nm;
		APTR h = FindDisplayInfo(id);
		ULONG w, ht, score;
		BOOL pc;

		visited++;
		if (!h)
			continue;
		if (GetDisplayInfoData(h, (UBYTE *)&dim, sizeof(dim), DTAG_DIMS, id) < 32)
			continue;
		if (dim.MaxDepth != mode_depth(v) && !(v->Depth == 32 && dim.MaxDepth == 32))
			continue;
		if (v->Depth == 32)
		{
			/* El SDK de Picasso96 (p96GetModeIDAttr, P96IDA_RGBFORMAT) da el formato del modo sin abrir la pantalla:
			 * solo RGBA y BGRA de 32 bits valen (RGB de 24 bits, ARGB y ABGR no). */
			ULONG pf = p96GetModeIDAttr(id, P96IDA_RGBFORMAT);

			if (pf != RGBFB_R8G8B8A8 && pf != RGBFB_B8G8R8A8)
				continue;
		}
		{
			ULONG k;
			BOOL skipped = FALSE;

			for (k = 0; k < nskip; k++)
				if (skip[k] == id)
					skipped = TRUE;
			if (skipped)
				continue;
		}
		if (dim.MaxRasterWidth < screen_width(v) || dim.MaxRasterHeight < screen_height(v))
			continue;
		w = (ULONG)(dim.Nominal.MaxX - dim.Nominal.MinX + 1);
		ht = (ULONG)(dim.Nominal.MaxY - dim.Nominal.MinY + 1);
		if (w < v->PartWidth || ht < v->PartHeight)
			continue;
		nm.Name[0] = 0;
		GetDisplayInfoData(h, (UBYTE *)&nm, sizeof(nm), DTAG_NAME, id);
		pc = contains(nm.Name, " PC");
		/* menor area sobrante = mejor; el "PC" gana a igualdad */
		score = (w * ht - v->PartWidth * v->PartHeight) * 2 + (pc ? 0 : 1);
		if (score < best_score)
		{
			best_score = score;
			best = id;
			*name_is_pc = pc;
		}
	}
	vc_debug("modos de pantalla recorridos", (LONG)visited);
	return best;
}

/* Diagnostico (0.1.74): cuando no hay modo, cuenta lo que ve el plugin. Dice, de los primeros modos de 24 o mas bits,
 * su ModeID, MaxDepth, el raster maximo y el nominal; asi se ve cual de los filtros de find_mode los descarta. */
static void list_modes(struct MLVideo *v)
{
	ULONG id = INVALID_ID, shown = 0;

	vc_say("pedido: ancho de la pantalla", (LONG)screen_width(v));
	vc_say("pedido: alto de la pantalla", (LONG)screen_height(v));
	while ((id = NextDisplayInfo(id)) != INVALID_ID && shown < 6)
	{
		struct DimensionInfo dim;
		APTR h = FindDisplayInfo(id);

		if (!h || GetDisplayInfoData(h, (UBYTE *)&dim, sizeof(dim), DTAG_DIMS, id) < 32 || dim.MaxDepth < 24)
			continue;
		shown++;
		vc_say("modo >=24 bits, ModeID", (LONG)id);
		vc_say("  formato P96 (RGBFB_*)", (LONG)p96GetModeIDAttr(id, P96IDA_RGBFORMAT));
		vc_say("  MaxDepth", (LONG)dim.MaxDepth);
		vc_say("  MaxRasterWidth", (LONG)dim.MaxRasterWidth);
		vc_say("  MaxRasterHeight", (LONG)dim.MaxRasterHeight);
		vc_say("  nominal ancho", (LONG)(dim.Nominal.MaxX - dim.Nominal.MinX + 1));
		vc_say("  nominal alto", (LONG)(dim.Nominal.MaxY - dim.Nominal.MinY + 1));
	}
	if (shown == 0)
		vc_say("ningun modo de 24 o mas bits en la lista de graphics.library", 0);
}

/* 0.1.78: lo que dicen Picasso96 y graphics.library del modo que se va a abrir (solo con MLPLUGDEBUG; los fallos usan vc_say). */
static void describe_mode(ULONG id)
{
	struct DimensionInfo dim;
	struct NameInfo nm;
	APTR h = FindDisplayInfo(id);

	if (!vc_debug_on)
		return;
	vc_debug("modo a abrir: P96IDA_WIDTH", (LONG)p96GetModeIDAttr(id, P96IDA_WIDTH));
	vc_debug("  P96IDA_HEIGHT", (LONG)p96GetModeIDAttr(id, P96IDA_HEIGHT));
	vc_debug("  P96IDA_DEPTH", (LONG)p96GetModeIDAttr(id, P96IDA_DEPTH));
	vc_debug("  P96IDA_BITSPERPIXEL", (LONG)p96GetModeIDAttr(id, P96IDA_BITSPERPIXEL));
	vc_debug("  P96IDA_RGBFORMAT", (LONG)p96GetModeIDAttr(id, P96IDA_RGBFORMAT));
	vc_debug("  P96IDA_STDBYTESPERROW", (LONG)p96GetModeIDAttr(id, P96IDA_STDBYTESPERROW));
	if (h && GetDisplayInfoData(h, (UBYTE *)&dim, sizeof(dim), DTAG_DIMS, id) >= 32)
	{
		vc_debug("  MaxRasterWidth", (LONG)dim.MaxRasterWidth);
		vc_debug("  MaxRasterHeight", (LONG)dim.MaxRasterHeight);
	}
	nm.Name[0] = 0;
	if (h && GetDisplayInfoData(h, (UBYTE *)&nm, sizeof(nm), DTAG_NAME, id) > 0)
		vc_debug_text("  nombre del modo", (const char *)nm.Name);
}

LONG vc_screen_open(struct MLVideo *v, ULONG display_id)
{
	struct RenderInfo ri;
	LONG lock;
	BOOL name_is_pc = TRUE;
	BOOL automatic = (display_id == INVALID_ID);
	ULONG skip[MAX_SKIP];
	ULONG nskip = 0;
	BOOL grid_auto = FALSE; /* 0.1.151: la cuadricula la ha elegido el plugin (no MLPLUGOPT); si falla se vuelve a 3 partes apiladas */

	part_size(v);
	v->NumParts = v->Opt.Parts ? v->Opt.Parts : MAX_PARTS; /* PARTS=n es solo para pruebas (MEDIDAS.md 10.3) */
	v->MinParts = v->Opt.Parts ? v->Opt.Parts : MIN_PARTS;
	v->Grid = v->Opt.Grid;
	if (v->Grid)
	{
		v->NumParts = MAX_PARTS; /* GRID: siempre las 4 (2x2); PARTS se ignora */
		v->MinParts = MAX_PARTS;
		if (v->Opt.Parts && v->Opt.Parts != MAX_PARTS)
			vc_say("GRID: PARTS se ignora, son 4", (LONG)v->Opt.Parts);
	}

	/* Con modo elegido por el programa, una sola vuelta. Con 32 bits y modo automatico, un modo cuyo formato no vale
	 * (24 bits, ARGB, ABGR) se cierra y se prueba el siguiente mejor. */
	for (;;)
	{
	BOOL format_ok = TRUE;

	if (automatic)
	{
		display_id = find_mode(v, &name_is_pc, skip, nskip);
		if (display_id == INVALID_ID && !v->Grid && !v->Opt.Parts && v->NumParts == MAX_PARTS)
		{
			/* 0.1.151: ningun modo da para 4 alturas apiladas (MaxRasterHeight 4096 a 1080p): antes de bajar a 3 partes, 4 en cuadricula 2x2 */
			v->Grid = TRUE;
			grid_auto = TRUE;
			vc_debug("ningun modo con sitio para 4 partes apiladas; se prueba la cuadricula 2x2", 0);
			continue;
		}
		if (display_id == INVALID_ID && grid_auto)
		{
			/* tampoco hay modo para la cuadricula (ancho o alto): 3 partes apiladas, como hasta la 0.1.150 */
			v->Grid = FALSE;
			grid_auto = FALSE;
			v->NumParts = MAX_PARTS - 1;
			vc_debug("ningun modo con sitio para la cuadricula 2x2; se prueba con 3 partes apiladas", (LONG)v->NumParts);
			continue;
		}
		if (display_id == INVALID_ID && v->NumParts > v->MinParts)
		{
			/* 0.1.77: ningun modo da para 4 alturas (MaxRasterHeight 4096 a 1080p): se prueba con una parte menos */
			v->NumParts--;
			vc_debug("ningun modo con sitio; se prueba con menos partes", (LONG)v->NumParts);
			continue;
		}
		if (display_id == INVALID_ID)
		{
			if (nskip == 0)
				list_modes(v);
			vc_say(v->Depth == 32 ? "ningun modo de 32 bits RGBA o BGRA con sitio para el ancho" : "ningun modo de 16 bits con sitio para el ancho", (LONG)screen_width(v));
			return MLERR_UNSUPPORTED;
		}
		vc_debug("modo elegido (ModeID)", (LONG)display_id);
	}

	{
		LONG os_error = 0; /* OSERR_* de OpenScreen (NDK intuition/screens.h) */
		/* 0.1.80, como VPUPlay: la profundidad es la que dice Picasso96 del modo (P96IDA_DEPTH: 32 para BGRA/RGBA de 32 bits),
		 * no la de DimensionInfo.MaxDepth (que cuenta colores); y se abre con p96OpenScreenTagList (P96SA_*). */
		ULONG open_depth = p96GetModeIDAttr(display_id, P96IDA_DEPTH);
		struct TagItem scr[] = {{P96SA_ErrorCode, (ULONG)&os_error},
		                        {P96SA_DisplayID, display_id},
		                        {P96SA_Width, screen_width(v)},
		                        {P96SA_Height, screen_height(v)},
		                        {P96SA_Depth, 0},
		                        {P96SA_Quiet, TRUE},
		                        {P96SA_ShowTitle, FALSE},
		                        {P96SA_Title, (ULONG) "Moonlight"}, /* 0.1.193: nombre en el ciclo de pantallas (Amiga+N/M); no es publica */
		                        {P96SA_AutoScroll, FALSE},
		                        {TAG_DONE, 0}};

		if (open_depth == 0)
			open_depth = mode_depth(v);
		scr[4].ti_Data = open_depth;
		vc_debug("profundidad pedida a p96OpenScreen (P96SA_Depth)", (LONG)open_depth);
		describe_mode(display_id);
		v->Screen = p96OpenScreenTagList(scr);
		if (!v->Screen)
			vc_say("p96OpenScreen fallo; codigo de error", os_error);
	}
	if (!v->Screen && grid_auto)
	{
		/* 0.1.151: la cuadricula (2 anchos x 2 altos, mas memoria que 3 partes apiladas) no abre: se vuelve a 3 apiladas, como hasta la 0.1.150 */
		vc_say("la cuadricula 2x2 no abre (alto pedido); se prueba con 3 partes apiladas", (LONG)screen_height(v));
		v->Grid = FALSE;
		grid_auto = FALSE;
		v->NumParts = MAX_PARTS - 1;
		continue;
	}
	if (!v->Screen)
	{
		vc_say("p96OpenScreen fallo; ancho pedido", (LONG)screen_width(v));
		vc_say("p96OpenScreen fallo; alto pedido", (LONG)screen_height(v));
		return MLERR_NODEVICE;
	}

	/* El formato real de los pixeles. Si Picasso96 no lo sabe decir, se deduce del nombre del modo. */
	{
		ULONG fmt = p96GetBitMapAttr(v->Screen->RastPort.BitMap, P96BMA_RGBFORMAT);

		vc_debug("formato de pixel de la pantalla (RGBFB_*)", (LONG)fmt);
		if (v->Depth == 32)
		{
			/* RGBA32 sale del decodificador en una pasada; BGRA32 pasa por el convertidor (developer-guide.md, 2.2). ARGB y ABGR no se admiten. */
			if (fmt == RGBFB_R8G8B8A8)
				v->OutFormat = VCF_RGBA32;
			else if (fmt == RGBFB_B8G8R8A8)
				v->OutFormat = VCF_BGRA32;
			else
				format_ok = FALSE;
		}
		else
		{
		switch (fmt)
		{
		case RGBFB_R5G6B5PC:
			v->OutFormat = VCF_RGB16;
			break;
		case RGBFB_R5G6B5:
			v->OutFormat = VCF_RGB16BE;
			break;
		case RGBFB_R5G5B5PC:
			v->OutFormat = VCF_RGB15;
			break;
		case RGBFB_R5G5B5:
			v->OutFormat = VCF_RGB15BE;
			break;
		default:
			vc_debug("Picasso96 no dice el formato (RGBFB_*); se deduce del nombre", (LONG)fmt);
			v->OutFormat = name_is_pc ? VCF_RGB16 : VCF_RGB16BE;
			break;
		}
		}
	}

	if (!format_ok)
	{
		vc_debug("modo descartado: formato sin soporte (ModeID)", (LONG)display_id);
		if (automatic && nskip < MAX_SKIP)
		{
			p96CloseScreen(v->Screen);
			v->Screen = NULL;
			skip[nskip++] = display_id;
			continue;
		}
		vc_say("formato de 32 bits sin soporte (solo RGBA y BGRA); elige otro modo con video.displayid", (LONG)display_id);
		return MLERR_UNSUPPORTED;
	}
	break;
	}

	/* Donde esta el bitmap en la memoria de video. Una pantalla a la vista no se mueve. */
	lock = p96LockBitMap(v->Screen->RastPort.BitMap, (UBYTE *)&ri, sizeof(ri));
	if (!lock)
	{
		vc_say("p96LockBitMap fallo", 0);
		return MLERR_NODEVICE;
	}
	v->BitMapMemory = ri.Memory;
	v->BytesPerRow = (ULONG)(UWORD)ri.BytesPerRow;
	p96UnlockBitMap(v->Screen->RastPort.BitMap, lock);
	if (((ULONG)v->BitMapMemory & 3) != 0)
	{
		vc_say("el bitmap no esta alineado a 4 bytes; direccion", (LONG)v->BitMapMemory);
		return MLERR_UNSUPPORTED; /* el VideoCore pide direccion alineada a 4 bytes */
	}

	{
		struct TagItem win[] = {{WA_CustomScreen, (ULONG)v->Screen},
		                        {WA_Left, 0},
		                        {WA_Top, 0},
		                        {WA_Width, v->Screen->Width},
		                        {WA_Height, v->Screen->Height},
		                        {WA_Borderless, TRUE},
		                        {WA_Backdrop, TRUE},
		                        {WA_Activate, TRUE},
		                        {WA_RMBTrap, TRUE},
		                        {WA_SimpleRefresh, TRUE},
		                        {WA_NoCareRefresh, TRUE},
		                        {TAG_DONE, 0}};

		v->Window = OpenWindowTagList(0, win);
	}
	if (!v->Window)
	{
		vc_say("no se pudo abrir la ventana", 0);
		return MLERR_NODEVICE;
	}
	if (grid_auto)
		vc_say("pantalla en cuadricula 2x2 elegida por el plugin: 4 partes apiladas no caben; alto de la pantalla", (LONG)screen_height(v));
	v->Shown = 0;
	return ML_OK;
}

void vc_screen_close(struct MLVideo *v)
{
	if (v->Window)
	{
		CloseWindow(v->Window);
		v->Window = 0;
	}
	if (v->Screen)
	{
		p96CloseScreen(v->Screen);
		v->Screen = 0;
	}
}

/*
 * 0.1.144: Picasso96API.doc (p96LockBitMap y "Picasso96 bitmaps"): la direccion del bitmap solo vale mientras se mantiene el
 * bloqueo, y Picasso96 puede moverlo en cuanto se suelta ("never assume the bitmap memory to stay at the same address").
 * vc_screen_open() lee la direccion una vez y la suelta, y el decodificador escribe en ella por DMA todo el flujo
 * (videocodec: "un bitmap a la vista no se mueve"). Esto vuelve a bloquear UN INSTANTE (la doc pide menos de un segundo),
 * compara con la direccion que se importo y avisa si cambio. Solo diagnostico: no cambia nada.
 */
void vc_screen_check_moved(struct MLVideo *v, const char *when)
{
	struct RenderInfo ri;
	LONG lock;
	APTR mem;
	ULONG bpr;

	if (!v->Screen)
		return;
	lock = p96LockBitMap(v->Screen->RastPort.BitMap, (UBYTE *)&ri, sizeof(ri));
	if (!lock)
		return;
	mem = ri.Memory;
	bpr = (ULONG)(UWORD)ri.BytesPerRow;
	p96UnlockBitMap(v->Screen->RastPort.BitMap, lock);
	if (mem != v->BitMapMemory || bpr != v->BytesPerRow)
	{
		vc_say(when, 0);
		vc_say("  EL BITMAP SE HA MOVIDO; direccion importada", (LONG)v->BitMapMemory);
		vc_say("  direccion ahora", (LONG)mem);
		vc_say("  bytes por fila importados", (LONG)v->BytesPerRow);
		vc_say("  bytes por fila ahora", (LONG)bpr);
	}
}

/*
 * 0.1.145: TRUE si la pantalla de video es la primera de Intuition. NDK intuition/intuitionbase.h: FirstScreen es la pantalla de delante y se
 * lee bajo LockIBase(0); intuition.doc: soltarlo pronto y no llamar a nada del sistema mientras se tiene (aqui solo se compara un puntero).
 */
BOOL vc_screen_is_front(struct MLVideo *v)
{
	ULONG l;
	BOOL f;

	if (!v->Screen || !IntuitionBase)
		return TRUE;
	l = LockIBase(0);
	f = ((struct IntuitionBase *)IntuitionBase)->FirstScreen == v->Screen;
	UnlockIBase(l);
	return f;
}

/*
 * 0.1.226 (API 1.22, MLVA_StatusText): el cuadro de estado, centrado en la parte 0 (la que esta a la vista antes de la primera imagen).
 * El decodificador solo escribe en las partes LIBRES y la 0 esta importada y a la vista, asi que dibujar en ella no choca con el DMA; pero
 * en cuanto se muestra la primera imagen la 0 se libera y el decodificador la rellena, y desde entonces no se toca (v->Presented).
 * Con la pantalla detras (P96 da su VRAM al Workbench, 0.1.145) tampoco.
 */
void vc_screen_status(struct MLVideo *v, const char *text)
{
	if (!v->Window || !v->Screen || v->Presented || v->Shown != 0 || !v->PartWidth)
		return;
	if (!vc_screen_is_front(v))
		return;
	vc_status_draw(&v->Status, v->Window->RPort, v->Screen->ViewPort.ColorMap, 0, 0, (LONG)v->StreamWidth, (LONG)v->PartHeight, text);
}

/*
 * 0.1.227 (API 1.23, MLVA_OverlayText): el overlay de estadisticas. Se pinta sobre la parte recien decodificada justo antes de mostrarla
 * (cada parte la reescribe el decodificador por DMA, asi que hay que repintarlo en cada imagen), en su esquina de arriba a la izquierda.
 * El RastPort de la ventana cubre toda la pantalla, de modo que las coordenadas son las del bitmap: con GRID la parte k esta en la columna
 * k%2 y la fila k/2; apiladas, en la fila k. Con la pantalla detras no se toca (0.1.145).
 */
void vc_screen_overlay_set(struct MLVideo *v, const char *text)
{
	if (!v->Window || !v->Screen)
		return;
	vc_overlay_mode(&v->Ov, 1);                      /* 0.1.229: en la pantalla propia, el cuadro se lee una vez y se copia (la mitad de coste) */
	vc_overlay_set(&v->Ov, v->Window->RPort, v->Screen->ViewPort.ColorMap, (LONG)v->StreamWidth, text);
}

void vc_screen_overlay(struct MLVideo *v, ULONG part)
{
	LONG x, y;

	if (!v->Ov.On || !v->Window || !vc_screen_is_front(v))
		return;
	x = v->Grid ? (LONG)((part % 2) * v->PartWidth) : 0;
	y = v->Grid ? (LONG)((part / 2) * v->PartHeight) : (LONG)(part * v->PartHeight);
	vc_overlay_draw(&v->Ov, v->Window->RPort, x + 8, y + 8);
}

/*
 * 0.3.1 (API 1.29, MLVA_WarnText): el aviso de mala conexion. Igual que el overlay de estadisticas (misma ruta y misma copia del cuadro) pero
 * abajo a la izquierda de la parte y en rojo, para que se vea aunque las estadisticas esten apagadas. Una sola linea.
 */
void vc_screen_warn_set(struct MLVideo *v, const char *text)
{
	if (!v->Window || !v->Screen)
		return;
	v->Wn.Warn = TRUE;                               /* antes del primer vc_overlay_set: elige la pluma */
	vc_overlay_mode(&v->Wn, 1);
	vc_overlay_set(&v->Wn, v->Window->RPort, v->Screen->ViewPort.ColorMap, (LONG)v->StreamWidth, text);
}

void vc_screen_warn(struct MLVideo *v, ULONG part)
{
	LONG x, y, h;

	if (!v->Wn.On || !v->Window || !vc_screen_is_front(v) || v->Wn.LineH <= 0)
		return;
	x = v->Grid ? (LONG)((part % 2) * v->PartWidth) : 0;
	y = v->Grid ? (LONG)((part / 2) * v->PartHeight) : (LONG)(part * v->PartHeight);
	h = (LONG)v->PartHeight - 8 - (LONG)v->Wn.PanelLines * v->Wn.LineH;   /* el texto acaba 8 puntos sobre el borde de abajo de la parte */
	if (h < 8)
		h = 8;
	vc_overlay_draw(&v->Wn, v->Window->RPort, x + 8, y + h);
}

/* Donde empieza la parte @part dentro del bitmap, en bytes: apiladas, k alturas; con GRID, fila k/2 y columna k%2 (la columna en bytes: ancho x bytes por pixel). */
ULONG vc_screen_part_offset(const struct MLVideo *v, ULONG part)
{
	if (v->Grid)
		return (part / 2) * v->PartHeight * v->BytesPerRow + (part % 2) * v->PartWidth * (v->Depth / 8);
	return part * v->PartHeight * v->BytesPerRow;
}

/* Pone a la vista la parte @part: un desplazamiento de la vista (en vertical; con GRID tambien en horizontal), sin copiar pixeles. */
void vc_screen_show_part(struct MLVideo *v, ULONG part)
{
	if ((++v->MoveCheck % 60) == 0)
		vc_screen_check_moved(v, "comprobacion periodica (cada 60 partes mostradas)");
	v->Screen->ViewPort.RasInfo->RxOffset = (WORD)(v->Grid ? (part % 2) * v->PartWidth : 0);
	v->Screen->ViewPort.RasInfo->RyOffset = (WORD)(v->Grid ? (part / 2) * v->PartHeight : part * v->PartHeight);
	ScrollVPort(&v->Screen->ViewPort);
}
