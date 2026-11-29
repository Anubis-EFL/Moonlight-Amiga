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
 * vc_calls.h - las llamadas a videocodec.library y a Picasso96API.library que
 * usa videocodec.mlplug, escritas a mano para vbcc con los registros de sus
 * ficheros SFD/FD (mismo metodo que plugins/mui/mui_calls.h).
 *
 *   videocodec.library (sfd/videocodec.sfd, bias 30):
 *     -30 VC_OpenSessionTagList(tags a0)     -36 VC_CloseSession(s a0)
 *     -42 VC_ImportPacket           -48 VC_ImportFrame(s a0, side d0, data a1)
 *     -54 VC_SendPacket(s a0, p a1) -60 VC_SendFrame
 *     -66 VC_Poll(s a0, item a1)    -72 VC_ReleaseFrame(s a0, f a1)
 *     -78 VC_ReleasePacket          -84 VC_Flush    -90 VC_SetAttrsTagList
 *     -96 VC_QueryCodec(index d0, info a0)
 *
 *   Picasso96API.library (Picasso96API_lib.fd, bias 30):
 *     -48 p96LockBitMap(bm a0, buffer a1, size d0)   -54 p96UnlockBitMap(bm a0, lock d0)
 *     -84 p96GetModeIDAttr(mode d0, attr d1)  (Picasso96API_lib.fd, 0.1.76)
 *     -42 p96GetBitMapAttr(bm a0, attr d0)           -60 p96BestModeIDTagList(tags a0)
 *     -90 p96OpenScreenTagList(tags a0)              -96 p96CloseScreen(screen a0)
 *
 * SIN PROBAR en el Amiga (compila con vbcc, ver CHANGELOG.md).
 */
#ifndef VC_CALLS_H
#define VC_CALLS_H

#include <exec/types.h>
#include <exec/libraries.h>
#include <utility/tagitem.h>
#include <intuition/screens.h>
#include <graphics/view.h>
#include <graphics/displayinfo.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <intuition/intuition.h>
#include <libraries/videocodec.h>
#include <libraries/Picasso96.h>
#include <devices/timer.h>

extern struct Library *VideoCodecBase;
extern struct Library *P96Base;
extern struct Library *IntuitionBase;
extern struct Library *GfxLib; /* graphics.library, para ScrollVPort() */

/* timer.device -60: ReadEClock(ev a0) devuelve la frecuencia del reloj (ticks por segundo) y deja la hora en @ev. */
/* intuition.library -414 / -420 (NDK FD/intuition_lib.fd): LockIBase(d0) y UnlockIBase(a0), para leer IntuitionBase->FirstScreen (0.1.145) */
ULONG ML_LockIBase(__reg("a6") struct Library *b, __reg("d0") ULONG n) = "\tjsr\t-414(a6)";
void ML_UnlockIBase(__reg("a6") struct Library *b, __reg("a0") ULONG l) = "\tjsr\t-420(a6)";
#define LockIBase(n) ML_LockIBase(IntuitionBase, (n))
#define UnlockIBase(l) ML_UnlockIBase(IntuitionBase, (l))

ULONG ML_ReadEClock(__reg("a6") struct Device *b, __reg("a0") struct EClockVal *ev) = "\tjsr\t-60(a6)";

/* graphics.library -588: ScrollVPort(vp a0). Escrita aqui para no depender de GfxBase de proto/graphics.h. */
void ML_ScrollVPort(__reg("a6") struct Library *b, __reg("a0") struct ViewPort *vp) = "\tjsr\t-588(a6)";
#define ScrollVPort(vp) ML_ScrollVPort(GfxLib, (vp))

/* graphics.library -792: GetVPModeID(vp a0), el ModeID de una pantalla abierta. */
ULONG ML_GetVPModeID(__reg("a6") struct Library *b, __reg("a0") struct ViewPort *vp) = "\tjsr\t-792(a6)";
#define GetVPModeID(vp) ML_GetVPModeID(GfxLib, (vp))

/* ---- videocodec.library ------------------------------------------------------------- */

struct VCSession *ML_VC_OpenSessionTagList(__reg("a6") struct Library *b, __reg("a0") struct TagItem *tags) = "\tjsr\t-30(a6)";
void ML_VC_CloseSession(__reg("a6") struct Library *b, __reg("a0") struct VCSession *s) = "\tjsr\t-36(a6)";
struct VCFrame *ML_VC_ImportFrame(__reg("a6") struct Library *b, __reg("a0") struct VCSession *s, __reg("d0") ULONG side,
                                  __reg("a1") APTR data) = "\tjsr\t-48(a6)";
LONG ML_VC_SendPacket(__reg("a6") struct Library *b, __reg("a0") struct VCSession *s,
                      __reg("a1") struct VCPacket *p) = "\tjsr\t-54(a6)";
LONG ML_VC_Poll(__reg("a6") struct Library *b, __reg("a0") struct VCSession *s,
                __reg("a1") struct VCItem *item) = "\tjsr\t-66(a6)";
void ML_VC_ReleaseFrame(__reg("a6") struct Library *b, __reg("a0") struct VCSession *s,
                        __reg("a1") struct VCFrame *f) = "\tjsr\t-72(a6)";
LONG ML_VC_QueryCodec(__reg("a6") struct Library *b, __reg("d0") ULONG index,
                      __reg("a0") struct VCCodecInfo *info) = "\tjsr\t-96(a6)";
/* 0.1.331 (TEMPORAL, diagnostico): videocodec.sfd, VC_GetBackendInfo(index d0, info a0), la funcion 13 (-30 - 12 * 6 = -102). */
LONG ML_VC_GetBackendInfo(__reg("a6") struct Library *b, __reg("d0") ULONG index, __reg("a0") struct VCInfo *info) = "\tjsr\t-102(a6)";

#define VC_OpenSessionTagList(t) ML_VC_OpenSessionTagList(VideoCodecBase, (t))
#define VC_CloseSession(s) ML_VC_CloseSession(VideoCodecBase, (s))
#define VC_ImportFrame(s, side, d) ML_VC_ImportFrame(VideoCodecBase, (s), (side), (d))
#define VC_SendPacket(s, p) ML_VC_SendPacket(VideoCodecBase, (s), (p))
#define VC_Poll(s, i) ML_VC_Poll(VideoCodecBase, (s), (i))
#define VC_ReleaseFrame(s, f) ML_VC_ReleaseFrame(VideoCodecBase, (s), (f))
#define VC_QueryCodec(i, info) ML_VC_QueryCodec(VideoCodecBase, (i), (info))
#define VC_GetBackendInfo(i, info) ML_VC_GetBackendInfo(VideoCodecBase, (i), (info)) /* 0.1.331 (TEMPORAL) */

/* ---- graphics.library: enumerar los modos de pantalla (FD de graphics.library) ---- */

ULONG ML_NextDisplayInfo(__reg("a6") struct Library *b, __reg("d0") ULONG id) = "\tjsr\t-732(a6)";
APTR ML_FindDisplayInfo(__reg("a6") struct Library *b, __reg("d0") ULONG id) = "\tjsr\t-726(a6)";
ULONG ML_GetDisplayInfoData(__reg("a6") struct Library *b, __reg("a0") APTR handle, __reg("a1") UBYTE *buf,
                            __reg("d0") ULONG size, __reg("d1") ULONG tag, __reg("d2") ULONG id) = "\tjsr\t-756(a6)";
#define NextDisplayInfo(id) ML_NextDisplayInfo(GfxLib, (id))
#define FindDisplayInfo(id) ML_FindDisplayInfo(GfxLib, (id))
#define GetDisplayInfoData(h, buf, size, tag, id) ML_GetDisplayInfoData(GfxLib, (h), (buf), (size), (tag), (id))

/* ---- intuition.library: pantallas y ventanas (FD de intuition.library) ---- */

struct Screen *ML_OpenScreenTagList(__reg("a6") struct Library *b, __reg("a0") APTR newscreen,
                                    __reg("a1") struct TagItem *tags) = "\tjsr\t-612(a6)";
LONG ML_CloseScreen(__reg("a6") struct Library *b, __reg("a0") struct Screen *s) = "\tjsr\t-66(a6)";
struct Window *ML_OpenWindowTagList(__reg("a6") struct Library *b, __reg("a0") APTR newwindow,
                                    __reg("a1") struct TagItem *tags) = "\tjsr\t-606(a6)";
void ML_CloseWindow(__reg("a6") struct Library *b, __reg("a0") struct Window *w) = "\tjsr\t-72(a6)";
/* intuition.library -510 / -516 (NDK FD): LockPubScreen(name a0) y UnlockPubScreen(name a0, screen a1) (0.1.182, videocodecwin: alto de la barra de la pantalla) */
struct Screen *ML_LockPubScreen(__reg("a6") struct Library *b, __reg("a0") CONST_STRPTR name) = "\tjsr\t-510(a6)";
void ML_UnlockPubScreen(__reg("a6") struct Library *b, __reg("a0") CONST_STRPTR name, __reg("a1") struct Screen *s) = "\tjsr\t-516(a6)";
#define LockPubScreen(n) ML_LockPubScreen(IntuitionBase, (n))
#define UnlockPubScreen(n, s) ML_UnlockPubScreen(IntuitionBase, (n), (s))
#define OpenScreenTagList(n, t) ML_OpenScreenTagList(IntuitionBase, (n), (t))
#define CloseScreen(s) ML_CloseScreen(IntuitionBase, (s))
#define OpenWindowTagList(n, t) ML_OpenWindowTagList(IntuitionBase, (n), (t))
#define CloseWindow(w) ML_CloseWindow(IntuitionBase, (w))

/* ---- dos.library: solo para vc_say() y el registro T:MLPlug.log (no se usa proto/dos.h: chocaria con nuestra base) ---- */

LONG ML_DosOutput(__reg("a6") struct Library *b) = "\tjsr\t-60(a6)";
LONG ML_DosGetVar(__reg("a6") struct Library *b, __reg("d1") const char *name, __reg("d2") char *buf,
                  __reg("d3") LONG size, __reg("d4") LONG flags) = "\tjsr\t-906(a6)";
LONG ML_DosWrite(__reg("a6") struct Library *b, __reg("d1") LONG fh, __reg("d2") const void *buf,
                 __reg("d3") LONG len) = "\tjsr\t-48(a6)";
LONG ML_DosOpen(__reg("a6") struct Library *b, __reg("d1") const char *name, __reg("d2") LONG mode) = "\tjsr\t-30(a6)";
LONG ML_DosClose(__reg("a6") struct Library *b, __reg("d1") LONG fh) = "\tjsr\t-36(a6)";
LONG ML_DosSeek(__reg("a6") struct Library *b, __reg("d1") LONG fh, __reg("d2") LONG pos,
                __reg("d3") LONG mode) = "\tjsr\t-66(a6)";
#define ML_MODE_READWRITE 1004 /* MODE_READWRITE: abre, o crea si no existe */
#define ML_MODE_NEWFILE 1006   /* MODE_NEWFILE: crea vacio */
#define ML_OFFSET_END 1        /* OFFSET_END */

/* ---- Picasso96API.library -------------------------------------------------------------- */

ULONG ML_p96GetBitMapAttr(__reg("a6") struct Library *b, __reg("a0") struct BitMap *bm,
                          __reg("d0") ULONG attr) = "\tjsr\t-42(a6)";
LONG ML_p96LockBitMap(__reg("a6") struct Library *b, __reg("a0") struct BitMap *bm, __reg("a1") UBYTE *buf,
                      __reg("d0") ULONG size) = "\tjsr\t-48(a6)";
void ML_p96UnlockBitMap(__reg("a6") struct Library *b, __reg("a0") struct BitMap *bm,
                        __reg("d0") LONG lock) = "\tjsr\t-54(a6)";
ULONG ML_p96GetModeIDAttr(__reg("a6") struct Library *b, __reg("d0") ULONG mode, __reg("d1") ULONG attr) = "\tjsr\t-84(a6)";
ULONG ML_p96BestModeIDTagList(__reg("a6") struct Library *b, __reg("a0") struct TagItem *tags) = "\tjsr\t-60(a6)";
struct Screen *ML_p96OpenScreenTagList(__reg("a6") struct Library *b, __reg("a0") struct TagItem *tags) = "\tjsr\t-90(a6)";
LONG ML_p96CloseScreen(__reg("a6") struct Library *b, __reg("a0") struct Screen *s) = "\tjsr\t-96(a6)";

/* -102 (0.1.178, videocodecwin): p96WritePixelArray(ri a0, SrcX d0, SrcY d1, rp a1, DestX d2, DestY d3, SizeX d4, SizeY d5); contado en el .fd saltando las lineas de comentario */
void ML_p96WritePixelArray(__reg("a6") struct Library *b, __reg("a0") struct RenderInfo *ri, __reg("d0") ULONG sx, __reg("d1") ULONG sy,
                           __reg("a1") struct RastPort *rp, __reg("d2") ULONG dx, __reg("d3") ULONG dy, __reg("d4") ULONG w,
                           __reg("d5") ULONG h) = "\tjsr\t-102(a6)";
#define p96WritePixelArray(ri, sx, sy, rp, dx, dy, w, h) ML_p96WritePixelArray(P96Base, (ri), (sx), (sy), (rp), (dx), (dy), (w), (h))

#define p96GetBitMapAttr(bm, a) ML_p96GetBitMapAttr(P96Base, (bm), (a))
#define p96LockBitMap(bm, buf, sz) ML_p96LockBitMap(P96Base, (bm), (buf), (sz))
#define p96UnlockBitMap(bm, l) ML_p96UnlockBitMap(P96Base, (bm), (l))
#define p96GetModeIDAttr(m, a) ML_p96GetModeIDAttr(P96Base, (m), (a))
#define p96BestModeIDTagList(t) ML_p96BestModeIDTagList(P96Base, (t))
#define p96OpenScreenTagList(t) ML_p96OpenScreenTagList(P96Base, (t))
#define p96CloseScreen(s) ML_p96CloseScreen(P96Base, (s))

/* -126 (0.1.226): p96RectFill(rp a1, MinX d0, MinY d1, MaxX d2, MaxY d3, color d4): relleno con un valor ARGB, sin plumas (Picasso96API.doc; contado en el .fd) */
void ML_p96RectFill(__reg("a6") struct Library *b, __reg("a1") struct RastPort *rp, __reg("d0") ULONG x0, __reg("d1") ULONG y0,
                    __reg("d2") ULONG x1, __reg("d3") ULONG y1, __reg("d4") ULONG argb) = "\tjsr\t-126(a6)";
#define p96RectFill(rp, x0, y0, x1, y1, c) ML_p96RectFill(P96Base, (rp), (x0), (y0), (x1), (y1), (c))

/* 0.1.228: p96ReadPixelArray -108 (ri a0, DestX d0, DestY d1, rp a1, SrcX d2, SrcY d3, SizeX d4, SizeY d5): contado en Picasso96API_lib.fd saltando comentarios; el overlay de la pantalla lee el cuadro una vez y lo copia con p96WritePixelArray */
void ML_p96ReadPixelArray(__reg("a6") struct Library *b, __reg("a0") struct RenderInfo *ri, __reg("d0") ULONG dx, __reg("d1") ULONG dy,
                          __reg("a1") struct RastPort *rp, __reg("d2") ULONG sx, __reg("d3") ULONG sy, __reg("d4") ULONG w,
                          __reg("d5") ULONG h) = "\tjsr\t-108(a6)";
#define p96ReadPixelArray(ri, dx, dy, rp, sx, sy, w, h) ML_p96ReadPixelArray(P96Base, (ri), (dx), (dy), (rp), (sx), (sy), (w), (h))

/* ---- graphics.library y diskfont.library (0.1.226, el cuadro de estado de vc_status.c). Numeros de NDK3.2/FD/graphics_lib.fd y diskfont_lib.fd ---- */

LONG ML_TextLength(__reg("a6") struct Library *b, __reg("a1") struct RastPort *rp, __reg("a0") CONST_STRPTR s,
                   __reg("d0") ULONG n) = "\tjsr\t-54(a6)";
void ML_Text(__reg("a6") struct Library *b, __reg("a1") struct RastPort *rp, __reg("a0") CONST_STRPTR s,
             __reg("d0") ULONG n) = "\tjsr\t-60(a6)";
void ML_SetFont(__reg("a6") struct Library *b, __reg("a1") struct RastPort *rp, __reg("a0") struct TextFont *f) = "\tjsr\t-66(a6)";
/* -72 (0.1.233): OpenFont(textAttr a0), graphics_lib.fd: la fuente que ya esta en memoria o en ROM (topaz), sin disco */
struct TextFont *ML_OpenFont(__reg("a6") struct Library *b, __reg("a0") struct TextAttr *ta) = "\tjsr\t-72(a6)";
void ML_CloseFont(__reg("a6") struct Library *b, __reg("a1") struct TextFont *f) = "\tjsr\t-78(a6)";
void ML_GfxMove(__reg("a6") struct Library *b, __reg("a1") struct RastPort *rp, __reg("d0") LONG x, __reg("d1") LONG y) = "\tjsr\t-240(a6)";
void ML_SetAPen(__reg("a6") struct Library *b, __reg("a1") struct RastPort *rp, __reg("d0") ULONG pen) = "\tjsr\t-342(a6)";
void ML_SetBPen(__reg("a6") struct Library *b, __reg("a1") struct RastPort *rp, __reg("d0") ULONG pen) = "\tjsr\t-348(a6)";
void ML_SetDrMd(__reg("a6") struct Library *b, __reg("a1") struct RastPort *rp, __reg("d0") ULONG mode) = "\tjsr\t-354(a6)";
LONG ML_ObtainBestPenA(__reg("a6") struct Library *b, __reg("a0") struct ColorMap *cm, __reg("d1") ULONG r, __reg("d2") ULONG g,
                       __reg("d3") ULONG bl, __reg("a1") struct TagItem *tags) = "\tjsr\t-840(a6)";
void ML_ReleasePen(__reg("a6") struct Library *b, __reg("a0") struct ColorMap *cm, __reg("d0") ULONG n) = "\tjsr\t-948(a6)";

struct TextFont *ML_OpenDiskFont(__reg("a6") struct Library *b, __reg("a0") struct TextAttr *ta) = "\tjsr\t-30(a6)";

#endif /* VC_CALLS_H */
