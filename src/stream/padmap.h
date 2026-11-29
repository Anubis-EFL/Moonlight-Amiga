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
 * padmap.h - de un suceso de mando del plugin de entrada a lo que hay que mandar al nucleo (paso K3a).
 * Especificacion: docs/MANDOS.md apartado 3.3.
 *
 * El plugin de mandos (lowlevel.mlplug, mas adelante otros) entrega MLInputEvent de clase MLIT_Pad y MLIT_PadArrival con su
 * propio numero de mando (MLInputPad.Index). El nucleo (Limelight.h) quiere LiSendControllerArrivalEvent y
 * LiSendMultiControllerEvent, con un numero de mando de 0 a 15 y una mascara con un bit por mando presente. Esta capa
 * hace esa traduccion y NADA MAS: no llama al nucleo ni a ningun plugin. Asi se prueba en el PC todo lo que se puede
 * equivocar (tests/host/stream/test_padmap.c, "make hoststream"): el reparto de numeros, la mascara, el mapa de botones,
 * la opcion padstick y las saturaciones.
 *
 * Reglas que copia de Moonlight Embedded (evdev.c / main.c):
 *   - al primer suceso de un mando se le da el PRIMER numero libre, se avisa de su llegada y despues se manda su estado;
 *   - solo se manda el estado cuando cambia;
 *   - al quitarse un mando se manda un evento vacio con su bit a 0 en la mascara.
 *
 * Los valores de salida son los de Limelight.h; session.c comprueba al compilar que coinciden (ML_PM_* contra *_FLAG y
 * LI_CTYPE_XBOX), de modo que esta cabecera no necesita incluirla.
 *
 * Convencion de ejes (la de Xbox y la del nucleo): X positivo hacia la derecha, Y positivo HACIA ARRIBA. Un plugin cuyo
 * hardware cuente al reves debe invertir el eje antes de entregarlo.
 */
#ifndef MOONLIGHT_PADMAP_H
#define MOONLIGHT_PADMAP_H

#include <moonlight/input_plugin.h>

/* Cuantos mandos admite el servidor como maximo (Sunshine: 16; GFE: 4, y es el servidor quien lo recorta). */
#define ML_PM_MAX 16

/* Que hay que hacer con el suceso. */
#define ML_PC_NONE 0     /* nada: no es para el servidor, no ha cambiado o no vale */
#define ML_PC_ARRIVAL 1  /* LiSendControllerArrivalEvent(Number, Mask, Type, Supported, Caps); si AlsoState, despues el estado */
#define ML_PC_STATE 2    /* LiSendMultiControllerEvent(Number, Mask, Buttons, Lt, Rt, Lx, Ly, Rx, Ry) */
#define ML_PC_REMOVE 3   /* LiSendMultiControllerEvent(Number, Mask, 0, 0, 0, 0, 0, 0, 0) con el bit de Number ya a 0 en Mask */
#define ML_PC_FULL 4     /* hay ya ML_PM_MAX mandos: este se descarta (no se manda nada) */

/* Valores de Limelight.h (comprobados en session.c). */
#define ML_PM_A 0x1000
#define ML_PM_B 0x2000
#define ML_PM_X 0x4000
#define ML_PM_Y 0x8000
#define ML_PM_UP 0x0001
#define ML_PM_DOWN 0x0002
#define ML_PM_LEFT 0x0004
#define ML_PM_RIGHT 0x0008
#define ML_PM_LB 0x0100
#define ML_PM_RB 0x0200
#define ML_PM_PLAY 0x0010
#define ML_PM_BACK 0x0020
#define ML_PM_LS_CLK 0x0040
#define ML_PM_RS_CLK 0x0080
#define ML_PM_SPECIAL 0x0400
#define ML_PM_CTYPE_XBOX 0x01

/* A donde va la direccion de un mando (los valores de MLPV_PadStick* de prefs.h; padmap.c no incluye prefs.h). */
#define ML_PM_STICK_DPAD 0  /* solo a la cruceta */
#define ML_PM_STICK_LEFT 1  /* solo a la palanca izquierda */
#define ML_PM_STICK_BOTH 2  /* a las dos */

struct ML_PadCmd
{
	int Kind;                      /* ML_PC_* */
	int AlsoState;                 /* ML_PC_ARRIVAL: 1 = el suceso traia estado; hay que mandarlo despues de la llegada */
	unsigned char Number;          /* numero de mando para el servidor, 0 a 15 */
	unsigned short Mask;           /* mascara de mandos presentes DESPUES de este suceso */
	unsigned char Type;            /* ML_PC_ARRIVAL: ML_PM_CTYPE_XBOX */
	unsigned long Supported;       /* ML_PC_ARRIVAL: botones que tiene (ML_PM_*) */
	unsigned short Caps;           /* ML_PC_ARRIVAL: capacidades (LI_CCAP_*); hoy 0 */
	int Buttons;                   /* ML_PC_STATE y AlsoState: ML_PM_* pulsados */
	unsigned char Lt, Rt;          /* gatillos 0 a 255 */
	short Lx, Ly, Rx, Ry;          /* palancas */
};

struct ML_PadMap
{
	int StickMode;                           /* ML_PM_STICK_* */
	unsigned long DeadRaw;                   /* zona muerta de las palancas en unidades de 32767; 0 = desactivada (docs/MANDOS.md 3.3.1) */
	unsigned short Mask;                     /* un bit por mando presente */
	unsigned char Used[ML_PM_MAX];           /* 1 = el numero esta ocupado */
	unsigned short PluginIndex[ML_PM_MAX];   /* el Index del plugin que tiene ese numero */
	struct ML_PadCmd Last[ML_PM_MAX];        /* ultimo estado mandado, para no repetirlo */
	unsigned long Arrivals, States, Removals, Discarded, Repeated; /* cuentas para el resumen */
};

/* Deja el mapa vacio. stickMode fuera de rango = ML_PM_STICK_DPAD. */
void ML_PadMapInit(struct ML_PadMap *m, int stickMode);

/* Zona muerta de las palancas, en % del recorrido (0 a 50; fuera de rango se limita; 0 = desactivada, que es lo de ML_PadMapInit). */
void ML_PadMapSetDeadZone(struct ML_PadMap *m, int percent);

/*
 * Zona muerta radial con reescalado de UNA palanca (docs/MANDOS.md 3.3.1): dentro de dzRaw (unidades de 32767) deja (0, 0);
 * fuera, conserva la direccion y reescala la magnitud para que arranque en 0 y llegue a 32767. dzRaw = 0 no toca nada.
 * Entera, sin coma flotante, sin raiz dentro de la zona. Publica para probarla en el PC.
 */
void ML_PadDeadZone(short *x, short *y, unsigned long dzRaw);

/* La mascara de /launch para @count mandos presentes: un bit por mando desde el 0 (0, 1, 3, 7...), con tope ML_PM_MAX. */
unsigned short ML_PadMaskForCount(unsigned long count);

/* Rellena cmd (siempre) con lo que hay que hacer con ev. Devuelve cmd->Kind. Solo mira MLIT_Pad y MLIT_PadArrival. */
int ML_PadMapEvent(struct ML_PadMap *m, const struct MLInputEvent *ev, struct ML_PadCmd *cmd);

/*
 * Para el cierre de la sesion: quita el siguiente mando que siga presente y rellena cmd como ML_PC_REMOVE. Devuelve 1 si
 * habia uno (hay que llamarla otra vez), 0 si ya no queda ninguno.
 */
int ML_PadMapNextRemoval(struct ML_PadMap *m, struct ML_PadCmd *cmd);

#endif /* MOONLIGHT_PADMAP_H */
