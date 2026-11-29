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
 * audioqueue.h - cola de paquetes de audio entre el hilo del nucleo y la tarea principal (paso K1).
 *
 * El nucleo entrega cada paquete Opus desde su hilo de audio, en un buffer que reutiliza al volver del
 * callback. El plugin de audio, como el de video, solo debe llamarse desde la tarea que lo abrio. Esta cola
 * hace de puente: el callback COPIA el paquete y la tarea principal lo recoge.
 *
 * Latencia minima (principio del proyecto): la cola es corta y, si se llena, se tira el paquete MAS VIEJO y
 * se conserva el nuevo. Nunca se hace esperar al productor ni se acumula retraso.
 *
 * Es pura (solo reserva memoria): se prueba en el PC (tests/host/stream/test_aq.c, "make hoststream").
 * Un productor y un consumidor; quien llama protege Push y Pop con UN mismo cerrojo.
 */
#ifndef MOONLIGHT_AUDIOQUEUE_H
#define MOONLIGHT_AUDIOQUEUE_H

#define ML_AQ_SLOTS 32          /* paquetes que caben a la vez: 160 ms con paquetes de 5 ms */
#define ML_AQ_SLOT_BYTES 1472   /* tamano maximo de un paquete (el de red mas grande); uno mayor se tira */

typedef struct
{
	unsigned char *data;        /* ML_AQ_SLOTS * ML_AQ_SLOT_BYTES bytes */
	unsigned short length[ML_AQ_SLOTS];
	unsigned long wr;           /* paquetes publicados (crece sin parar) */
	unsigned long rd;           /* paquetes ya recogidos o tirados */
	unsigned long dropped;      /* paquetes viejos tirados por cola llena */
	unsigned long oversize;     /* paquetes tirados por no caber en un hueco */
} ML_AudioQueue;

/* 0 si bien, -1 si falta memoria. */
int ML_AqInit(ML_AudioQueue *q);
void ML_AqFree(ML_AudioQueue *q);

/* Copia el paquete a la cola. Con la cola llena tira el mas viejo. 0 si entro; 1 si entro tirando uno viejo; -1 si no cabe en un hueco (no entra). */
int ML_AqPush(ML_AudioQueue *q, const void *data, int length);

/* Saca el paquete mas viejo y lo copia a out (de al menos ML_AQ_SLOT_BYTES). Devuelve su longitud, o 0 si no hay. */
int ML_AqPop(ML_AudioQueue *q, void *out);

/* Paquetes esperando. */
unsigned long ML_AqCount(const ML_AudioQueue *q);

#endif /* MOONLIGHT_AUDIOQUEUE_H */
