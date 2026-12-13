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
 * tick.h - un temporizador para esperar con Wait() (paso J3).
 *
 * La tarea principal de MLStream espera a la vez la senal de la cola de fotogramas, Ctrl-C y
 * este temporizador. Cada vez que salta se vuelve a armar con ML_TickStart(). Vive en su propio
 * modulo porque devices/timer.h define "struct timeval", que choca con la de las cabeceras de
 * red que incluye el nucleo: asi mlstream.c no necesita incluirla.
 *
 * Habla con timer.device: no entra en la prueba del PC. SIN PROBAR en el Amiga.
 */
#ifndef MOONLIGHT_TICK_H
#define MOONLIGHT_TICK_H

#include <exec/types.h>

/* Abre timer.device. 0 si bien, -1 si no. */
int ML_TickOpen(void);

/* La mascara de senal para Wait(); 0 si no esta abierto. */
ULONG ML_TickMask(void);

/* Arma el temporizador a @ms milisegundos (una sola vez; no debe haber otro pendiente). */
void ML_TickStart(ULONG ms);

/* Como ML_TickStart(), pero si hay uno pendiente lo cancela antes: cambia el plazo. */
void ML_TickRestart(ULONG ms);

/* Recoge el aviso del temporizador que ha saltado (hay que llamarlo antes de armar otro). */
void ML_TickAck(void);

/* Cancela lo pendiente y lo cierra todo. Se puede llamar sin haber abierto o dos veces. */
void ML_TickClose(void);

/*
 * 0.4.2: temporizadores EXTRA, uno por tarea. El de arriba es unico (variables estaticas) y es el de la tarea principal; la
 * tarea de video necesita el suyo, creado y usado SIEMPRE por ella (el puerto de mensajes reserva una senal de la tarea que lo crea). Misma
 * semantica que ML_Tick*: UNIT_MICROHZ y, si no, UNIT_VBLANK. No cambia nada de lo anterior.
 */
struct ML_Timer;

/* Abre un temporizador en la tarea que llama. NULL si no se pudo. */
struct ML_Timer *ML_TimerOpen(void);

/* La mascara de senal para Wait(); 0 si @t es NULL. */
ULONG ML_TimerMask(struct ML_Timer *t);

/* Arma el temporizador a @ms ms; si hay uno pendiente lo cancela antes (cambia el plazo). */
void ML_TimerRestart(struct ML_Timer *t, ULONG ms);

/* Recoge el aviso del temporizador que ha saltado. */
void ML_TimerAck(struct ML_Timer *t);

/* Cancela lo pendiente y lo cierra todo; tambien con NULL. Solo desde la tarea que lo abrio. */
void ML_TimerClose(struct ML_Timer *t);

#endif /* MOONLIGHT_TICK_H */
