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
 * framequeue.h - cola de fotogramas entre el hilo del nucleo y la tarea principal (paso J3).
 *
 * El nucleo de moonlight-common-c entrega cada fotograma comprimido desde su hilo de
 * decodificacion, con los datos en buffers que reutiliza al volver del callback. El plugin
 * de video, en cambio, solo debe llamarse desde la tarea que lo abrio y puede tardar. Esta
 * cola hace de puente: el callback COPIA el fotograma y la tarea principal lo recoge.
 *
 * Es pura: no llama a AmigaOS (solo reserva memoria), asi que se prueba en el PC
 * (tests/host/stream, "make hoststream").
 *
 * Un productor y un consumidor. Quien llama protege con UN cerrojo las funciones que tocan
 * los indices: Begin, Commit, Peek, Release, NoteDrop y Dropped. Append NO lo necesita: solo
 * escribe en el hueco que Begin entrego, que el consumidor no ve hasta el Commit.
 *
 *   productor:  slot = Begin();  Append() ...;  Commit();     (Begin y Commit con el cerrojo)
 *   consumidor: slot = Peek();   ...usar...;    Release();    (Peek y Release con el cerrojo)
 *
 * El puntero que da Peek vale hasta el Release.
 */
#ifndef MOONLIGHT_FRAMEQUEUE_H
#define MOONLIGHT_FRAMEQUEUE_H

#define ML_FQ_SLOTS 8                      /* fotogramas que caben a la vez */
#define ML_FQ_MAX_PIECES 8                 /* trozos distintos seguidos por fotograma */
#define ML_FQ_MAX_BYTES (4UL * 1024 * 1024) /* tope de un fotograma */
#define ML_FQ_FIRST_BYTES (64UL * 1024)    /* tamano inicial del bloque de un hueco */

/* Un trozo de un fotograma: tipo (MLVBT_*) y donde esta dentro de ML_FqSlot.data. */
typedef struct
{
	int type;
	unsigned long offset;
	unsigned long length;
} ML_FqPiece;

/* Un hueco de la cola. Los campos son de lectura para el consumidor. */
typedef struct
{
	unsigned char *data;    /* los bytes del fotograma, trozo tras trozo */
	unsigned long capacity; /* tamano reservado */
	unsigned long length;   /* bytes usados */
	unsigned long number;   /* numero de fotograma del protocolo */
	unsigned long stamp;    /* hora de llegada en ms (0.1.57): la pone quien llama tras Begin; la cola no la toca */
	int key;                /* 1 si es fotograma clave (IDR) */
	int pieceCount;
	ML_FqPiece piece[ML_FQ_MAX_PIECES];
} ML_FqSlot;

typedef struct
{
	ML_FqSlot slot[ML_FQ_SLOTS];
	unsigned long wr;      /* fotogramas publicados (crece sin parar) */
	unsigned long rd;      /* fotogramas ya liberados */
	unsigned long dropped; /* fotogramas que el productor ha tirado */
} ML_FrameQueue;

void ML_FqInit(ML_FrameQueue *q);
void ML_FqFree(ML_FrameQueue *q); /* devuelve la memoria de todos los huecos */

/* El hueco que hay que rellenar, o NULL si la cola esta llena. Lo deja vacio y le pone numero y clave. */
ML_FqSlot *ML_FqBegin(ML_FrameQueue *q, unsigned long number, int key);

/*
 * Anade @length bytes de tipo @type al hueco. Funde con el trozo anterior si es del mismo tipo.
 * 0 si bien; -1 si no hay memoria, pasa del tope o hay mas trozos distintos de los que caben
 * (el fotograma entero hay que tirarlo: no se llama a Commit).
 */
int ML_FqAppend(ML_FqSlot *slot, int type, const void *data, unsigned long length);

void ML_FqCommit(ML_FrameQueue *q);            /* publica el hueco que dio Begin */
ML_FqSlot *ML_FqPeek(ML_FrameQueue *q);        /* el mas antiguo publicado, o NULL */
void ML_FqRelease(ML_FrameQueue *q);           /* libera el que dio Peek */
unsigned long ML_FqCount(const ML_FrameQueue *q); /* cuantos hay publicados */
void ML_FqNoteDrop(ML_FrameQueue *q);          /* el productor tiro un fotograma */
unsigned long ML_FqDropped(const ML_FrameQueue *q);

#endif /* MOONLIGHT_FRAMEQUEUE_H */
