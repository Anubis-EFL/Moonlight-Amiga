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
 * vc_status.c - el cuadro de estado del video (ver vc_status.h). SIN PROBAR en el Amiga.
 */
#include <exec/types.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <graphics/view.h>
#include <dos/dosextens.h>
#include <exec/nodes.h>
#include <proto/exec.h>

#include "vc_calls.h"
#include "vc_status.h"

#define MAX_LINES 8
#define PAD 18          /* margen interior del cuadro (desde el borde interior) */
#define LINE_GAP 6      /* espacio entre lineas */
#define TITLE_GAP 6     /* espacio extra bajo el titulo */
#define SPIN_GAP 12     /* espacio entre el spinner y el titulo */
#define COL_SHADOW 0xFF050505UL /* ARGB del contorno exterior */
#define COL_EDGE 0xFFC8C8C8UL  /* ARGB del marco claro (2 puntos) */
#define COL_INNER 0xFF4A4A4AUL /* ARGB de la linea fina interior */
#define GRAD_TOP 0x34UL        /* gris del fondo arriba */
#define GRAD_BOT 0x16UL        /* gris del fondo abajo */
#define GRAD_BANDS 8
#define COL_RED 0xFFE02020UL   /* el punto rojo del spinner */
#define COL_WHITE 0xFFFFFFFFUL
#define SPIN_DOTS 12
#define BG_HOLD 35      /* 0.1.242: % de la altura que se queda en blanco antes de empezar el rojo */
#define BG_BANDS 128    /* 0.1.239: fondo del arranque: degradado vertical suave (128 franjas, o una por fila si el alto es menor), de blanco (arriba) a rojo (abajo) */
#define BG_TOP_R 0xFFL
#define BG_TOP_G 0xFFL
#define BG_TOP_B 0xFFL
#define BG_BOT_R 0xD0L
#define BG_BOT_G 0x20L
#define BG_BOT_B 0x20L
#define SPIN_TRAIL 6    /* puntos de estela que pasan de rojo a blanco */
#define TK_SLOTS 10     /* 0.1.237: huecos de la fila de checks: uno por etapa completada (hay 11 etapas, la ultima no se completa dentro del cuadro) */
#define TK_GAP 8        /* espacio entre el ultimo texto y la fila de checks */
#define COL_TK_SHORT 0xFF5FB4E0UL /* el brazo corto (\) del check: azul claro algo mas oscuro */
#define COL_TK_LONG 0xFFFF9A2EUL  /* el brazo largo (/): naranja */
#define COL_TK_OFF 0xFF404040UL   /* 0.1.240: el check de un hueco pendiente (los dos brazos): gris apagado */
#define COL_TK_CUR 0xFFFFFFFFUL   /* 0.1.240: marco del hueco de la etapa actual */

/* 0.1.230: el spinner: 12 puntos blancos en anillo y uno rojo que gira dejando una estela que vuelve a blanco. Posiciones en centesimas del radio. */
static const WORD SpinPos[SPIN_DOTS][2] = {{0, -100}, {50, -87}, {87, -50}, {100, 0}, {87, 50}, {50, 87},
                                           {0, 100}, {-50, 87}, {-87, 50}, {-100, 0}, {-87, -50}, {-50, -87}};

/* Textos mas largos que van a salir en el cuadro: con ellos se calcula su tamano UNA vez (fijo, no cambia de un paso a otro). */
static const char *const RefText[] = {
	/* 0.1.232: el paso: "Etapa 11 de 11: " con cada nombre de etapa de StatusStageName (session.c), mas los pasos de fuera de las etapas; vale el que salga mas ancho en pixeles */
	"Etapa 11 de 11: Iniciando la plataforma", "Etapa 11 de 11: Resolviendo el servidor", "Etapa 11 de 11: Preparando el audio",
	"Etapa 11 de 11: Negociando con el servidor (RTSP)", "Etapa 11 de 11: Preparando el control", "Etapa 11 de 11: Preparando el video",
	"Etapa 11 de 11: Preparando la entrada", "Etapa 11 de 11: Abriendo el flujo de control", "Etapa 11 de 11: Abriendo el flujo de video",
	"Etapa 11 de 11: Abriendo el flujo de audio", "Etapa 11 de 11: Abriendo el flujo de entrada",
	"Reanudando la aplicaci\363n en el servidor...", "Lanzando la aplicaci\363n en el servidor...", "Esperando el primer fotograma...",
	/* el tiempo: con cifras de mas */
	"0000,0 s - fotogramas recibidos: 000000", "0000,0 s - en este paso: 0000 s", NULL};

/* 0.1.232: abre un tipo de letra de disco sin que DOS saque el requester "Please insert volume FONTS:" si ese volumen no esta: pr_WindowPtr = -1 durante la llamada
 * (intuition.doc, OpenWindow/Requester NOTES: "A pr_WindowPtr of -1 prevents requesters from coming up at all"; algunos requesters del sistema de ficheros no se pueden suprimir).
 * Solo si quien llama es un Process (si es una Task simple no hay pr_WindowPtr); se restaura el valor anterior. */
static struct TextFont *open_disk_font(struct Library *lib, struct TextAttr *ta)
{
	struct Task *t = FindTask(NULL);
	struct TextFont *f;

	if (t && t->tc_Node.ln_Type == NT_PROCESS)
	{
		struct Process *pr = (struct Process *)t;
		APTR oldwin = pr->pr_WindowPtr;

		pr->pr_WindowPtr = (APTR)-1;
		f = ML_OpenDiskFont(lib, ta);
		pr->pr_WindowPtr = oldwin;
		return f;
	}
	return ML_OpenDiskFont(lib, ta);
}

static ULONG ref_len(const char *t)
{
	ULONG n = 0;

	while (t[n])
		n++;
	return n;
}

static ULONG spin_color(ULONG d)
{
	ULONG g, rb;

	if (d >= SPIN_TRAIL)
		return COL_WHITE;
	g = 0x20UL + (0xFFUL - 0x20UL) * d / SPIN_TRAIL;
	rb = 0xE0UL + (0xFFUL - 0xE0UL) * d / SPIN_TRAIL;
	return 0xFF000000UL | (rb << 16) | (g << 8) | g;
}

/* 0.1.233: un punto redondo de diametro dd con 2 o 3 p96RectFill (el cuadrado sin las esquinas: 2 puntos de corte si dd>=8, si no 1). Antes una llamada por fila (unas 100 por dibujo). */
static void dot_draw(struct RastPort *rp, LONG x, LONG y, LONG dd, ULONG col)
{
	LONG c = dd >= 8 ? 2 : 1;

	p96RectFill(rp, x + c, y, x + dd - 1 - c, y + dd - 1, col);
	p96RectFill(rp, x, y + c, x + dd - 1, y + dd - 1 - c, col);
	if (c == 2)
		p96RectFill(rp, x + 1, y + 1, x + dd - 2, y + dd - 2, col);
}

static void spin_draw(struct RastPort *rp, LONG cx, LONG cy, LONG r, LONG dot, ULONG phase)
{
	ULONG k;

	for (k = 0; k < SPIN_DOTS; k++)
	{
		ULONG d = (phase + SPIN_DOTS - k) % SPIN_DOTS;     /* cuantos pasos va el punto rojo por delante de este */
		LONG x = cx + (LONG)SpinPos[k][0] * r / 100 - dot / 2;
		LONG y = cy + (LONG)SpinPos[k][1] * r / 100 - dot / 2;

		dot_draw(rp, x, y, dot, spin_color(d));
	}
}

/* 0.1.234: el degradado del fondo, solo las filas ra..rb y las columnas xa..xb (el mismo reparto en bandas para el cuadro entero y para repintar solo el texto) */
static void grad_fill(struct RastPort *rp, LONG y0, LONG bh, LONG ra, LONG rb, LONG xa, LONG xb)
{
	LONG gy0 = y0 + 4, gh = bh - 8, i;

	for (i = 0; i < GRAD_BANDS; i++)
	{
		LONG ya = gy0 + gh * i / GRAD_BANDS, yb = gy0 + gh * (i + 1) / GRAD_BANDS - 1;
		ULONG g = GRAD_TOP - (GRAD_TOP - GRAD_BOT) * (ULONG)i / (GRAD_BANDS - 1);

		if (ya < ra)
			ya = ra;
		if (yb > rb)
			yb = rb;
		if (yb >= ya && xb >= xa)
			p96RectFill(rp, xa, ya, xb, yb, 0xFF000000UL | (g << 16) | (g << 8) | g);
	}
}

/* 0.1.238/0.1.239: el fondo de todo el rectangulo (ax, ay, aw, ah) mientras dura el arranque: franjas con p96RectFill, UNA vez (antes del marco) */
static void bg_fill(struct RastPort *rp, LONG ax, LONG ay, LONG aw, LONG ah)
{
	LONG n = ah < BG_BANDS ? ah : BG_BANDS, i, hold, m;

	if (n < 2)
		return;
	hold = n * BG_HOLD / 100;                  /* 0.1.242: las primeras franjas siguen blancas */
	m = n - 1 - hold;                          /* franjas que quedan para pasar a rojo (>= 1) */
	if (m < 1)
		m = 1;
	for (i = 0; i < n; i++)
	{
		LONG u = i > hold ? i - hold : 0;       /* 0 en la parte blanca; luego sube hasta m */
		LONG ya = ay + ah * i / n, yb = ay + ah * (i + 1) / n - 1;
		LONG r = BG_TOP_R + (BG_BOT_R - BG_TOP_R) * (u * u) / (m * m);
		LONG g = BG_TOP_G + (BG_BOT_G - BG_TOP_G) * (u * u) / (m * m);
		LONG bl = BG_TOP_B + (BG_BOT_B - BG_TOP_B) * (u * u) / (m * m);   /* 0.1.241: curva cuadratica (t*t): el blanco aguanta mas y el rojo llega sobre todo abajo */

		if (yb >= ya)
			p96RectFill(rp, ax, ya, ax + aw - 1, yb, 0xFF000000UL | ((ULONG)r << 16) | ((ULONG)g << 8) | (ULONG)bl);
	}
}

/* 0.1.231: marco y fondo: contorno oscuro con las esquinas recortadas, marco claro de 2 puntos, linea fina interior y fondo con degradado vertical en bandas */
static void box_draw(struct RastPort *rp, LONG x0, LONG y0, LONG bw, LONG bh)
{
	LONG x1 = x0 + bw - 1, y1 = y0 + bh - 1;

	p96RectFill(rp, x0 + 2, y0, x1 - 2, y1, COL_SHADOW);
	p96RectFill(rp, x0 + 1, y0 + 1, x1 - 1, y1 - 1, COL_SHADOW);
	p96RectFill(rp, x0, y0 + 2, x1, y1 - 2, COL_SHADOW);
	p96RectFill(rp, x0 + 1, y0 + 1, x1 - 1, y1 - 1, COL_EDGE);
	p96RectFill(rp, x0 + 3, y0 + 3, x1 - 3, y1 - 3, COL_INNER);
	grad_fill(rp, y0, bh, y0 + 4, y0 + bh - 5, x0 + 4, x1 - 4);
}

/* 0.1.237: el doble check (propio, dos brazos de colores distintos). Geometria en centesimas de unidad, 9 unidades de alto (y 100..1000), la base y las dos puntas son horizontales:
 * brazo largo (/): bordes x = 340 + (1000-y)/2 y 450 + (1000-y)/2; brazo corto (\), solo para y >= 650: borde izquierdo 125 + (y-650)*215/350, 110 de ancho; en y=1000 los dos brazos tienen la MISMA base (340..450).
 * Cada fila de pixeles es un rectangulo por brazo. Se pinta primero el segundo check (desplazado 160) y encima el primero: el / del primero tapa lo que cruza del \ del segundo.
 * @th = alto en pixeles; un pixel = 900/th centesimas. */
static void tick_row(struct RastPort *rp, LONG x, LONG y, LONG th, LONG j, LONG dx, BOOL longarm, ULONG col)
{
	LONG yu = 100 + 900 * (2 * j + 1) / (2 * th);   /* centro de la fila, en centesimas */
	LONG xl, xr, xa, xb;

	if (longarm)
	{
		xl = 340 + (1000 - yu) / 2 + dx;
		xr = 450 + (1000 - yu) / 2 + dx;
	}
	else
	{
		if (yu < 650)
			return;
		xl = 125 + (yu - 650) * 215 / 350 + dx;
		xr = xl + 110;
	}
	xa = x + xl * th / 900;
	xb = x + xr * th / 900 - 1;
	if (xb < xa)
		xb = xa;
	p96RectFill(rp, xa, y + j, xb, y + j, col);
}

static void tick_draw(struct RastPort *rp, LONG x, LONG y, LONG th, BOOL done)
{
	LONG j, k;

	for (k = 1; k >= 0; k--)               /* k = 1: el segundo (detras); k = 0: el primero (delante) */
		for (j = 0; j < th; j++)
		{
			tick_row(rp, x, y, th, j, k * 160, FALSE, done ? COL_TK_SHORT : COL_TK_OFF);
			tick_row(rp, x, y, th, j, k * 160, TRUE, done ? COL_TK_LONG : COL_TK_OFF);
		}
}

/* ancho en pixeles de un doble check de alto @th (10,55 unidades) */
static LONG tick_width(LONG th)
{
	return 1055 * th / 900 + 1;
}

/* 0.1.233: Topaz de ROM (siempre esta, sin disco ni diskfont.library): 9 para el titulo y 8 para el resto, con graphics.library/OpenFont. Es de ancho fijo: el cuadro mide siempre lo mismo. */
static struct TextAttr BigAttr = {(STRPTR) "topaz.font", 9, FS_NORMAL, FPF_ROMFONT};
static struct TextAttr MidAttr = {(STRPTR) "topaz.font", 8, FS_NORMAL, FPF_ROMFONT};

/* 0.1.243 (API 1.24): copia los textos de referencia; si el cuadro ya tiene tamano (se dibujo) no se cambia nada, porque el tamano es fijo */
void vc_status_setref(struct MLStatusBox *b, const char *text)
{
	ULONG n = 0;

	if (!b || !text || b->W != 0)
		return;
	while (text[n] && n < sizeof(b->Ref) - 1)
	{
		b->Ref[n] = text[n];
		n++;
	}
	b->Ref[n] = 0;
}

void vc_status_free(struct MLStatusBox *b)
{
	b->Ref[0] = 0;
	if (b->Font)
	{
		ML_CloseFont(GfxLib, b->Font);
		b->Font = NULL;
	}
	if (b->Font2)
	{
		ML_CloseFont(GfxLib, b->Font2);
		b->Font2 = NULL;
	}
	if (b->DiskLib)
	{
		CloseLibrary(b->DiskLib);
		b->DiskLib = NULL;
	}
	b->W = b->H = 0;
	b->TH = 0;
	b->Ticks = 0;
	b->Drawn = FALSE;
	b->FontTried = FALSE;
}

/* 0.1.231: el tipo de letra de la linea idx: 0 = titulo (el grande), el resto el mediano; si falta alguno, el otro o el que traia el RastPort */
static void status_setfont(const struct MLStatusBox *b, struct RastPort *rp, struct TextFont *old, ULONG idx)
{
	struct TextFont *f = idx == 0 ? b->Font : (b->Font2 ? b->Font2 : b->Font);

	if (!f)
		f = old;
	if (f)
		ML_SetFont(GfxLib, rp, f);
}

static LONG status_width(const struct MLStatusBox *b, struct RastPort *rp, struct TextFont *old, ULONG idx, const char *t, ULONG n)
{
	status_setfont(b, rp, old, idx);
	return (LONG)(WORD)ML_TextLength(GfxLib, rp, (CONST_STRPTR)t, n);
}

void vc_status_draw(struct MLStatusBox *b, struct RastPort *rp, struct ColorMap *cm, LONG ax, LONG ay, LONG aw, LONG ah, const char *text)
{
	const char *line[MAX_LINES];
	ULONG len[MAX_LINES];
	ULONG n = 0, i;
	LONG maxw = 0, bw, bh, x0, y0, h0, h1, base0, base1, ty;
	LONG penw, peng;
	LONG want = -1;          /* 0.1.237: etapas completadas segun el texto ("Etapa N de M" -> N-1); -1 = el texto no es de una etapa */
	struct TextFont *old;
	const char *p;

	if (!b || !rp || !text || !text[0] || aw <= 0 || ah <= 0)
		return;
	/* las lineas: cada '\n' parte el texto */
	for (p = text; n < MAX_LINES;)
	{
		const char *e = p;

		while (*e && *e != '\n')
			e++;
		line[n] = p;
		len[n] = (ULONG)(e - p);
		n++;
		if (!*e)
			break;
		p = e + 1;
	}
	/* 0.1.237/0.1.243: la primera cifra de la segunda linea ("Etapa N de M: ...", en cualquier idioma) es la etapa en que va: N-1 completadas.
	 * Las lineas de paso sin cifras ("Esperando el primer fotograma...") no cambian la fila. */
	if (n >= 2)
	{
		ULONG q = 0;
		LONG v = 0;

		while (q < len[1] && (line[1][q] < '0' || line[1][q] > '9'))
			q++;
		while (q < len[1] && line[1][q] >= '0' && line[1][q] <= '9' && v < 1000)
			v = v * 10 + (line[1][q++] - '0');
		if (v >= 1)
			want = v - 1;
	}
	/* los dos tipos de letra (Topaz 9 y 8), una sola vez; si OpenFont diese NULL se usa el de la pantalla */
	if (!b->FontTried)
	{
		b->FontTried = TRUE;
		b->Font = ML_OpenFont(GfxLib, &BigAttr);
		b->Font2 = ML_OpenFont(GfxLib, &MidAttr);
	}
	old = rp->Font;
	status_setfont(b, rp, old, 0);
	h0 = (LONG)rp->TxHeight;
	base0 = (LONG)rp->TxBaseline;
	status_setfont(b, rp, old, 1);
	h1 = (LONG)rp->TxHeight;
	base1 = (LONG)rp->TxBaseline;
	/* 0.1.233: el tamano se calcula UNA vez (la primera) y ya no cambia nunca: con los textos de referencia (los mas largos) y 3 lineas. Un texto mas ancho que el cuadro se recorta. */
	{
		LONG sr, sd, spinH;
		LONG lines = (LONG)n < 3 ? 3 : (LONG)n;

		if (b->W == 0)
		{
			ULONG r;

			b->SR = aw >= 1000 ? 20 : 14;                   /* 0.1.234: el spinner tambien se fija en el primer dibujo */
			b->SD = aw >= 1000 ? 8 : 6;
			b->TH = aw >= 1000 ? 24 : 18;                   /* 0.1.237: alto de la fila de checks */
			for (i = 0; i < n; i++)
			{
				LONG w = status_width(b, rp, old, i ? 1 : 0, line[i], len[i]);

				if (w > maxw)
					maxw = w;
			}
			if (b->Ref[0])
			{
				/* 0.1.243: los textos de referencia que mando el programa (en el idioma del usuario) */
				const char *q = b->Ref;

				while (*q)
				{
					const char *e = q;
					LONG w;

					while (*e && *e != '\n')
						e++;
					w = status_width(b, rp, old, 1, q, (ULONG)(e - q));
					if (w > maxw)
						maxw = w;
					q = *e ? e + 1 : e;
				}
			}
			else
				for (r = 0; RefText[r]; r++)
				{
					LONG w = status_width(b, rp, old, 1, RefText[r], ref_len(RefText[r]));

					if (w > maxw)
						maxw = w;
				}
			if (maxw < 2 * b->SR + b->SD)
				maxw = 2 * b->SR + b->SD;
			b->W = maxw + 2 * PAD + 8;
			b->H = 2 * PAD + 8 + 2 * b->SR + b->SD + SPIN_GAP + h0 + TITLE_GAP + (lines - 1) * h1 + (lines - 2) * LINE_GAP + TK_GAP + b->TH;
		}
		sr = b->SR;
		sd = b->SD;
		spinH = 2 * sr + sd;
		bw = b->W;
		bh = b->H;
		/* recortar lo que no quepa: se quitan letras del final hasta que entre */
		for (i = 0; i < n; i++)
		{
			while (len[i] > 0 && status_width(b, rp, old, i ? 1 : 0, line[i], len[i]) > bw - 2 * (PAD + 4))
				len[i]--;
		}
		x0 = ax + (aw - bw) / 2;
		y0 = ay + (ah - bh) / 2;
		if (x0 < ax)
			x0 = ax;
		if (y0 < ay)
			y0 = ay;
		ty = y0 + 4 + PAD + spinH + SPIN_GAP;
		/* 0.1.234: el marco y el fondo se pintan una vez (o si cambio el sitio); despues solo el texto (se borra su zona con el degradado) y los puntos, que se repintan
		 * todos en el mismo sitio y no hace falta borrarlos: asi no se repinta el cuadro entero 10 veces por segundo */
		if (!b->Drawn || b->X0 != x0 || b->Y0 != y0)
		{
			bg_fill(rp, ax, ay, aw, ah);                    /* 0.1.238: el fondo del arranque, antes del marco */
			box_draw(rp, x0, y0, bw, bh);
			b->Drawn = TRUE;
			b->X0 = x0;
			b->Y0 = y0;
			b->Ticks = (ULONG)-1L;                           /* 0.1.240: la fila aun no esta pintada */
		}
		else
			grad_fill(rp, y0, bh, ty - SPIN_GAP / 2, y0 + bh - 5 - PAD - b->TH - TK_GAP / 2, x0 + 4, x0 + bw - 5);
		/* 0.1.240: la fila de checks: los 10 huecos se ven siempre; hecho = doble check de colores, actual = hueco con marco blanco, pendiente = check gris apagado.
		 * Se repinta la fila entera (borrar con el degradado + 10 huecos) solo cuando cambia el numero de etapas completadas (10 veces como mucho) o tras pintar el marco */
		{
			ULONG cur = want >= 0 ? (ULONG)(want > TK_SLOTS ? TK_SLOTS : want) : (b->Ticks == (ULONG)-1L ? 0UL : b->Ticks);

			if (cur != b->Ticks)
			{
				LONG th = b->TH, tw = tick_width(th), gap = th / 2, total, tx, ty2 = y0 + bh - 4 - PAD - th, k, m, fr = th >= 24 ? 2 : 1;

				while (TK_SLOTS * tw + (TK_SLOTS - 1) * gap > bw - 2 * (PAD + 4) && gap > 2)
					gap--;
				m = gap / 2 - 1 < 3 ? gap / 2 - 1 : 3;           /* margen del marco alrededor del hueco */
				if (m < 0)
					m = 0;
				total = TK_SLOTS * tw + (TK_SLOTS - 1) * gap;
				tx = x0 + (bw - total) / 2;
				grad_fill(rp, y0, bh, ty2 - 4, ty2 + th + 3, x0 + 4, x0 + bw - 5);
				for (k = 0; k < TK_SLOTS; k++)
				{
					LONG sx = tx + k * (tw + gap);

					tick_draw(rp, sx, ty2, th, (ULONG)k < cur);
					if ((ULONG)k == cur)
					{
						LONG fx0 = sx - m, fx1 = sx + tw - 1 + m, fy0 = ty2 - m, fy1 = ty2 + th - 1 + m;

						p96RectFill(rp, fx0, fy0, fx1, fy0 + fr - 1, COL_TK_CUR);
						p96RectFill(rp, fx0, fy1 - fr + 1, fx1, fy1, COL_TK_CUR);
						p96RectFill(rp, fx0, fy0, fx0 + fr - 1, fy1, COL_TK_CUR);
						p96RectFill(rp, fx1 - fr + 1, fy0, fx1, fy1, COL_TK_CUR);
					}
				}
				b->Ticks = cur;
			}
		}
		spin_draw(rp, x0 + bw / 2, y0 + 4 + PAD + sr + sd / 2, sr, sd, b->Phase % SPIN_DOTS);
		b->Phase++;
	}
	/* las plumas del texto: blanco el titulo y el paso, gris claro el tiempo (ObtainBestPenA, graphics.library V39) */
	penw = cm ? ML_ObtainBestPenA(GfxLib, cm, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0xFFFFFFFFUL, NULL) : -1;
	peng = cm ? ML_ObtainBestPenA(GfxLib, cm, 0xB0B0B0B0UL, 0xB0B0B0B0UL, 0xB0B0B0B0UL, NULL) : -1;
	ML_SetDrMd(GfxLib, rp, JAM1);
	for (i = 0; i < n; i++)
	{
		LONG w = status_width(b, rp, old, i ? 1 : 0, line[i], len[i]);
		LONG top = i == 0 ? ty : ty + h0 + TITLE_GAP + ((LONG)i - 1) * (h1 + LINE_GAP);
		LONG pen = i >= 2 ? peng : penw;

		ML_SetAPen(GfxLib, rp, pen >= 0 ? (ULONG)pen : 1UL);
		ML_GfxMove(GfxLib, rp, x0 + (bw - w) / 2, top + (i == 0 ? base0 : base1));   /* texto centrado */
		ML_Text(GfxLib, rp, (CONST_STRPTR)line[i], len[i]);
	}
	if (penw >= 0)
		ML_ReleasePen(GfxLib, cm, (ULONG)penw);
	if (peng >= 0)
		ML_ReleasePen(GfxLib, cm, (ULONG)peng);
	if ((b->Font || b->Font2) && old)
		ML_SetFont(GfxLib, rp, old); /* el RastPort vuelve a su tipo de letra: este se cierra antes que la ventana */
}

/* ---- Overlay de estadisticas (0.1.227, API 1.23) --------------------------------------------------------------------- */

static struct TextAttr OvAttr = {(STRPTR) "Helvetica.font", 12, FS_NORMAL, FPF_DISKFONT};

static void overlay_release_pens(struct MLOverlay *o)
{
	if (o->Cm)
	{
		if (o->Pen >= 0)
			ML_ReleasePen(GfxLib, o->Cm, (ULONG)o->Pen);
		if (o->BackPen >= 0)
			ML_ReleasePen(GfxLib, o->Cm, (ULONG)o->BackPen);
	}
	o->Pen = o->BackPen = -1;
}

static void overlay_free_snap(struct MLOverlay *o)
{
	if (o->Buf)
	{
		FreeVec(o->Buf);
		o->Buf = NULL;
	}
	o->BufSize = 0;
	o->SnapValid = FALSE;
}

void vc_overlay_mode(struct MLOverlay *o, ULONG mode)
{
	if (mode > 1)
		mode = 0;
	if (mode != o->Mode)
	{
		o->Mode = mode;
		o->SnapValid = FALSE;                         /* la siguiente imagen pinta directo y vuelve a copiar */
		o->Painted = FALSE;
		o->BgDone = FALSE;
	}
}

BOOL vc_overlay_rect(const struct MLOverlay *o, LONG x, LONG y, LONG *x0, LONG *y0, LONG *x1, LONG *y1)
{
	if (!o->On || o->LineH <= 0)
		return FALSE;
	*x0 = x - 8;
	*y0 = y - 8;
	*x1 = x + o->PanelW + 5;
	*y1 = y + (LONG)o->PanelLines * o->LineH + 3;
	return TRUE;
}

void vc_overlay_free(struct MLOverlay *o)
{
	o->Painted = FALSE;
	o->BgDone = FALSE;
	overlay_free_snap(o);
	overlay_release_pens(o);
	o->Cm = NULL;
	o->On = FALSE;
	if (o->Font)
	{
		ML_CloseFont(GfxLib, o->Font);
		o->Font = NULL;
	}
	if (o->DiskLib)
	{
		CloseLibrary(o->DiskLib);
		o->DiskLib = NULL;
	}
	o->FontTried = FALSE;
}

void vc_overlay_set(struct MLOverlay *o, struct RastPort *rp, struct ColorMap *cm, LONG aw, const char *text)
{
	const char *p;
	struct TextFont *old;
	ULONG n = 0, i, used = 0;
	LONG maxw = 0, w[OV_LINES];

	if (!text || !text[0] || !rp)
	{
		o->On = FALSE;                               /* apagado: las plumas y la fuente se sueltan al cerrar */
		return;
	}
	if (!o->On)
		o->BgDone = FALSE;                           /* 0.1.236: estaba apagado: el video pudo tapar el fondo */
	o->Painted = FALSE;
	o->SnapValid = FALSE;                            /* texto nuevo: la copia del cuadro ya no vale (modo 1) */
	/* el tipo de letra, una sola vez; se abre AQUI (al activarlo) y no al pintar: abrirlo lee disco */
	if (!o->FontTried)
	{
		o->FontTried = TRUE;
		if (aw >= 1000)
		{
			o->DiskLib = OpenLibrary((CONST_STRPTR) "diskfont.library", 36);
			if (o->DiskLib)
				o->Font = open_disk_font(o->DiskLib, &OvAttr);
		}
	}
	/* plumas: una vez por pantalla (texto casi blanco sobre un fondo casi negro) */
	if (cm != o->Cm || o->Pen < 0)
	{
		overlay_release_pens(o);
		o->Cm = cm;
		if (cm)
		{
			if (o->Warn)
				o->Pen = ML_ObtainBestPenA(GfxLib, cm, 0xFFFFFFFFUL, 0x50505050UL, 0x50505050UL, NULL);   /* 0.3.1: texto rojo claro sobre rojo oscuro */
			else
				o->Pen = ML_ObtainBestPenA(GfxLib, cm, 0xFFFFFFFFUL, 0xFFFFFFFFUL, 0xFFFFFFFFUL, NULL);
			o->BackPen = ML_ObtainBestPenA(GfxLib, cm, 0x10101010UL, 0x10101010UL, 0x10101010UL, NULL);
		}
	}
	/* las lineas y su ancho con este tipo de letra */
	old = rp->Font;
	if (o->Font)
		ML_SetFont(GfxLib, rp, o->Font);
	for (p = text; n < OV_LINES;)
	{
		const char *e = p;
		ULONG len;

		while (*e && *e != '\n')
			e++;
		len = (ULONG)(e - p);
		if (used + len + 40 >= OV_TEXT)
			break;
		o->Off[n] = (UWORD)used;
		for (i = 0; i < len; i++)
			o->Text[used + i] = p[i];
		o->Len[n] = (UWORD)len;
		w[n] = (LONG)(WORD)ML_TextLength(GfxLib, rp, (CONST_STRPTR)&o->Text[used], len);
		if (w[n] > maxw)
			maxw = w[n];
		used += len + 40;                           /* hueco para los espacios de relleno */
		n++;
		if (!*e)
			break;
		p = e + 1;
	}
	/* el panel es un rectangulo fijo: ancho = el mayor visto (con una linea tipica de referencia como minimo) y alto = las lineas mas altas vistas; solo crece */
	{
		static const char ref[] = "Decodif. 000,0 ms  Present. 00000 us  En dec. 00,0";

		if (!o->Warn)                                /* 0.3.1: el aviso mide solo su texto */
		{
			w[0] = (LONG)(WORD)ML_TextLength(GfxLib, rp, (CONST_STRPTR)ref, sizeof(ref) - 1);
			if (w[0] > maxw)
				maxw = w[0];
		}
		if (maxw > o->PanelW)
			o->PanelW = maxw;
		if (n > o->PanelLines)
			o->PanelLines = n;
	}
	o->LineH = (LONG)rp->TxHeight;                   /* con el tipo de letra del overlay puesto */
	if (o->Font && old)
		ML_SetFont(GfxLib, rp, old);
	o->NLines = n;
	o->On = n > 0;
}

/* 0.1.228: lee el cuadro recien pintado en (x0, y0) para copiarlo en las imagenes siguientes (modo 1). Si algo no se puede, se queda en directo. */
/* 0.1.229: lee el cuadro recien pintado en (x0, y0) para copiarlo en las imagenes siguientes (modo 1). Si algo no se puede, se queda en directo. */
static void overlay_capture(struct MLOverlay *o, struct RastPort *rp, LONG x0, LONG y0, LONG w, LONG h)
{
	struct BitMap *bm = rp->BitMap;
	ULONG fmt, bpp, need;
	struct RenderInfo ri;

	if (!bm || !P96Base || w <= 0 || h <= 0 || !p96GetBitMapAttr(bm, P96BMA_ISP96))
		return;
	bpp = p96GetBitMapAttr(bm, P96BMA_BYTESPERPIXEL);
	if (bpp < 2)
		return;                                       /* 8 bits con paleta: se queda en directo */
	fmt = p96GetBitMapAttr(bm, P96BMA_RGBFORMAT);
	need = (ULONG)w * (ULONG)h * bpp;
	if (o->BufSize < need)
	{
		if (o->Buf)
			FreeVec(o->Buf);
		o->Buf = AllocVec(need, MEMF_PUBLIC);
		o->BufSize = o->Buf ? need : 0;
	}
	if (!o->Buf)
		return;
	ri.Memory = o->Buf;
	ri.BytesPerRow = (WORD)((ULONG)w * bpp);
	ri.pad = 0;
	ri.RGBFormat = (RGBFTYPE)fmt;
	p96ReadPixelArray(&ri, 0, 0, rp, (ULONG)x0, (ULONG)y0, (ULONG)w, (ULONG)h);
	o->SnapW = w;
	o->SnapH = h;
	o->SnapValid = TRUE;
}

void vc_overlay_draw(struct MLOverlay *o, struct RastPort *rp, LONG x, LONG y)
{
	struct TextFont *old;
	LONG yh, base, x0, y0, x1, y1;
	ULONG i;

	if (!o->On || !rp)
		return;
	x0 = x - 8;                                      /* el cuadro llega al borde de arriba a la izquierda de la imagen */
	y0 = y - 8;
	if (o->SnapValid && o->Mode == 1 && o->Buf)
	{
		/* 0.1.229: el cuadro ya esta leido; solo se copia con p96WritePixelArray (la mitad de coste que pintar el texto) */
		struct RenderInfo ri;
		ULONG bpp = p96GetBitMapAttr(rp->BitMap, P96BMA_BYTESPERPIXEL);

		ri.Memory = o->Buf;
		ri.BytesPerRow = (WORD)((ULONG)o->SnapW * bpp);
		ri.pad = 0;
		ri.RGBFormat = (RGBFTYPE)p96GetBitMapAttr(rp->BitMap, P96BMA_RGBFORMAT);
		p96WritePixelArray(&ri, 0, 0, rp, (ULONG)x0, (ULONG)y0, (ULONG)o->SnapW, (ULONG)o->SnapH);
		o->Painted = TRUE;
		return;
	}
	old = rp->Font;
	if (o->Font)
		ML_SetFont(GfxLib, rp, o->Font);
	yh = (LONG)rp->TxHeight;
	o->LineH = yh;
	base = (LONG)rp->TxBaseline;
	x1 = x + o->PanelW + 5;
	y1 = y + (LONG)o->PanelLines * yh + 3;
	/* el fondo: un rectangulo del mismo tamano siempre (ARGB, como el cuadro de estado) y el texto encima sin fondo propio.
	 * 0.1.236 (ventana, modo 0): el rectangulo entero solo la primera vez (o si cambia el tamano); despues cada linea se borra y se escribe seguida, asi no se ve
	 * el cuadro vacio ni un instante entero (antes parpadeaba cada segundo: borrar todo y escribir las 5 lineas despues, sin doble buffer). */
	{
		BOOL inc = o->Mode == 0 && o->BgDone && o->BgW == o->PanelW && o->BgLines == o->PanelLines && o->BgLineH == yh;

		if (!inc)
		{
			p96RectFill(rp, x0, y0, x1, y1, o->Warn ? 0xFF500000UL : 0xFF101010UL);
			o->BgDone = o->Mode == 0;
			o->BgW = o->PanelW;
			o->BgLines = o->PanelLines;
			o->BgLineH = yh;
		}
		ML_SetAPen(GfxLib, rp, o->Pen >= 0 ? (ULONG)o->Pen : 1UL);
		ML_SetDrMd(GfxLib, rp, JAM1);
		for (i = 0; i < o->PanelLines; i++)
		{
			if (inc)
				p96RectFill(rp, x0, y + (LONG)i * yh, x1, y + (LONG)(i + 1) * yh - 1, o->Warn ? 0xFF500000UL : 0xFF101010UL);
			if (i < o->NLines)
			{
				ML_GfxMove(GfxLib, rp, x, y + (LONG)i * yh + base);
				ML_Text(GfxLib, rp, (CONST_STRPTR)&o->Text[o->Off[i]], o->Len[i]);
			}
		}
	}
	if (o->Font && old)
		ML_SetFont(GfxLib, rp, old);
	o->Painted = TRUE;
	if (o->Mode == 1 && !o->SnapValid)
		overlay_capture(o, rp, x0, y0, x1 - x0 + 1, y1 - y0 + 1);   /* 0.1.228: para copiar en las imagenes siguientes */
}
