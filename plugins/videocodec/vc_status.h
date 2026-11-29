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
 * vc_status.h - el cuadro de estado que se dibuja en la pantalla (o la ventana) del video mientras llega el primer fotograma (API 1.22,
 * MLVA_StatusText). Lo comparten videocodec.mlplug y videocodecwin.mlplug.
 *
 * Solo funciones documentadas: graphics.library (Text, TextLength, SetFont, Move, SetAPen, ObtainBestPenA, ReleasePen), diskfont.library
 * (OpenDiskFont, opcional: un tipo de letra mas grande) y Picasso96API.library (p96RectFill, relleno con un ARGB, sin plumas).
 *
 * SIN PROBAR en el Amiga.
 */
#ifndef VC_STATUS_H
#define VC_STATUS_H

#include <exec/types.h>
#include <graphics/rastport.h>
#include <graphics/view.h>

/* Lo que recuerda el cuadro entre una vez y otra: su tamano (0.1.230: fijo, calculado con los textos de referencia; solo crece si un texto es aun mayor) y el tipo de letra. */
struct MLStatusBox
{
	LONG W, H;               /* tamano del cuadro ya dibujado, en pixeles; 0 = aun no hay */
	struct TextFont *Font;   /* el tipo de letra grande, o NULL (se usa el de la pantalla) */
	struct TextFont *Font2;  /* 0.1.231: el tipo de letra mediano (el paso y el tiempo), o NULL */
	struct Library *DiskLib; /* diskfont.library, o NULL */
	BOOL FontTried;          /* ya se intento abrir el tipo de letra */
	ULONG Phase;             /* 0.1.230: por donde va el spinner (sube en cada dibujo) */
	BOOL Drawn;              /* 0.1.234: el marco y el fondo ya estan pintados en (X0, Y0): en los dibujos siguientes solo se repinta el texto y el spinner */
	LONG X0, Y0;             /* 0.1.234: donde se pintaron */
	LONG SR, SD;             /* 0.1.234: radio del anillo y diametro de los puntos, fijos desde el primer dibujo */
	char Ref[1004];          /* 0.1.243 (API 1.24): copia de MLVA_StatusRefText (los textos mas largos, lineas separadas por '\n'); vacia = se usan los de referencia del plugin */
	LONG TH;                 /* 0.1.237: alto en pixeles de la fila de checks (fijo desde el primer dibujo) */
	ULONG Ticks;             /* 0.1.237/0.1.240: etapas completadas ya pintadas en la fila de huecos (-1 = la fila aun no esta pintada) */
};

/*
 * Dibuja @text (lineas separadas por '\\n') en un cuadro centrado en el rectangulo (ax, ay, aw, ah) del RastPort @rp. @cm es el ColorMap de la
 * pantalla (para la pluma del texto). Solo se debe llamar mientras ese rectangulo no lo escriba el decodificador.
 */
/* 0.1.243 (API 1.24, MLVA_StatusRefText): guarda los textos de referencia para calcular el tamano del cuadro; solo vale antes del primer dibujo */
void vc_status_setref(struct MLStatusBox *b, const char *text);

void vc_status_draw(struct MLStatusBox *b, struct RastPort *rp, struct ColorMap *cm, LONG ax, LONG ay, LONG aw, LONG ah, const char *text);

/* Cierra el tipo de letra y diskfont.library. Antes de cerrar graphics.library. */
void vc_status_free(struct MLStatusBox *b);

/*
 * 0.1.227 (API 1.23, MLVA_OverlayText): el overlay de estadisticas, que a diferencia del cuadro de estado se pinta en CADA imagen
 * (el decodificador reescribe cada parte por DMA), en la esquina de arriba a la izquierda y sin caja: cada linea con fondo propio (JAM2).
 * El texto se prepara una sola vez al recibirlo (lineas igualadas con espacios, tipo de letra, plumas) para que pintar sea lo mas barato posible.
 */
#define OV_LINES 16
#define OV_TEXT 1600

struct MLOverlay
{
	BOOL Warn;               /* 0.3.1 (API 1.29, MLVA_WarnText): es el aviso de mala conexion: pluma roja y fondo rojo oscuro, una linea del ancho del texto. Lo pone el plugin una vez al crearlo */
	BOOL On;                 /* hay texto que pintar */
	struct TextFont *Font;   /* el tipo de letra del overlay, o NULL (el de la pantalla) */
	struct Library *DiskLib; /* diskfont.library, o NULL */
	BOOL FontTried;
	struct ColorMap *Cm;     /* de donde salen las plumas */
	LONG Pen, BackPen;       /* texto y fondo; -1 = no hay (se usan la 1 y la 0) */
	ULONG NLines;
	UWORD Off[OV_LINES], Len[OV_LINES]; /* donde empieza cada linea en Text y cuanto mide */
	char Text[OV_TEXT];
	LONG PanelW;             /* ancho del panel: solo crece, para que el rectangulo no cambie de tamano */
	ULONG PanelLines;        /* alto del panel en lineas: solo crece */
	/* 0.1.229: como se pinta en cada imagen. 0 = Text directo (videocodecwin: el cuadro se pinta una vez por segundo); 1 = copia: el cuadro se
	 * pinta directo UNA vez (al recibir texto nuevo), se lee con p96ReadPixelArray a un buffer ARGB y el resto de imagenes lo copia con
	 * p96WritePixelArray (videocodec: la mitad de coste que pintar el texto cada vez, medido por el usuario: 598 us frente a 1188 us). Lo fija
	 * cada plugin con vc_overlay_mode; no es una preferencia. */
	ULONG Mode;
	BOOL SnapValid;          /* hay una copia del cuadro actual (se pierde al recibir texto nuevo o cambiar de modo) */
	LONG SnapW, SnapH;       /* tamano de esa copia */
	APTR Buf;                /* modo 1: la copia en memoria (AllocVec) */
	ULONG BufSize;
	BOOL Painted;            /* 0.1.228: el cuadro actual ya esta pintado (videocodecwin lo pinta una vez por texto y no lo tapa con el video) */
	LONG LineH;              /* alto de linea con el tipo de letra del overlay; 0 = aun no se sabe */
	BOOL BgDone;             /* 0.1.236 (modo 0, ventana): el fondo del cuadro ya esta pintado con este tamano y este alto de linea; solo se repinta linea a linea */
	LONG BgW, BgLineH;
	ULONG BgLines;
};

/* 0.1.228: el rectangulo que ocupa el cuadro si su esquina de texto esta en (x, y) (el cuadro llega al borde de arriba a la izquierda de la imagen). FALSE si no se sabe. */
BOOL vc_overlay_rect(const struct MLOverlay *o, LONG x, LONG y, LONG *x0, LONG *y0, LONG *x1, LONG *y1);

/* Fija el metodo de pintado (0 directo, 1 copia; otro valor = 0). */
void vc_overlay_mode(struct MLOverlay *o, ULONG mode);

/* Prepara @text (lineas separadas por '\n'); NULL o vacio lo apaga. @aw es el ancho de la imagen (elige el tipo de letra). Desde la tarea que abrio el flujo. */
void vc_overlay_set(struct MLOverlay *o, struct RastPort *rp, struct ColorMap *cm, LONG aw, const char *text);

/* Pinta el overlay con la esquina de arriba a la izquierda en (x, y) de @rp. */
void vc_overlay_draw(struct MLOverlay *o, struct RastPort *rp, LONG x, LONG y);

/* Libera plumas, tipo de letra y diskfont.library. Antes de cerrar la pantalla y graphics.library. */
void vc_overlay_free(struct MLOverlay *o);

#endif /* VC_STATUS_H */
