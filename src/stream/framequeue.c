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
 * framequeue.c - la cola de fotogramas. Ver framequeue.h.
 *
 * La memoria de los huecos se reserva con AllocVec (segura entre tareas) en el Amiga y con
 * malloc en el PC. El bloque de un hueco crece cuando hace falta y se conserva al liberarlo.
 */
#include <string.h>

#include "framequeue.h"

#ifdef __VBCC__
#include <exec/types.h>
#include <exec/memory.h>
#include <proto/exec.h>
#define FQ_ALLOC(n) ((unsigned char *)AllocVec((n), MEMF_PUBLIC))
#define FQ_FREE(p) FreeVec(p)
#else
#include <stdlib.h>
#define FQ_ALLOC(n) ((unsigned char *)malloc(n))
#define FQ_FREE(p) free(p)
#endif

void ML_FqInit(ML_FrameQueue *q)
{
	memset(q, 0, sizeof(*q));
}

void ML_FqFree(ML_FrameQueue *q)
{
	int i;

	for (i = 0; i < ML_FQ_SLOTS; i++)
		if (q->slot[i].data)
			FQ_FREE(q->slot[i].data);
	ML_FqInit(q);
}

ML_FqSlot *ML_FqBegin(ML_FrameQueue *q, unsigned long number, int key)
{
	ML_FqSlot *s;

	if (q->wr - q->rd >= ML_FQ_SLOTS)
		return NULL;
	s = &q->slot[q->wr % ML_FQ_SLOTS];
	s->length = 0;
	s->pieceCount = 0;
	s->number = number;
	s->key = key ? 1 : 0;
	return s;
}

/* Hace que quepan @need bytes en el bloque del hueco, conservando lo ya escrito. */
static int reserve(ML_FqSlot *s, unsigned long need)
{
	unsigned long cap;
	unsigned char *block;

	if (need > ML_FQ_MAX_BYTES)
		return -1;
	if (need <= s->capacity)
		return 0;
	cap = s->capacity ? s->capacity : ML_FQ_FIRST_BYTES;
	while (cap < need)
		cap *= 2;
	if (cap > ML_FQ_MAX_BYTES)
		cap = ML_FQ_MAX_BYTES;
	block = FQ_ALLOC(cap);
	if (!block)
		return -1;
	if (s->data)
	{
		memcpy(block, s->data, s->length);
		FQ_FREE(s->data);
	}
	s->data = block;
	s->capacity = cap;
	return 0;
}

int ML_FqAppend(ML_FqSlot *slot, int type, const void *data, unsigned long length)
{
	ML_FqPiece *last;

	if (length == 0)
		return 0;
	if (reserve(slot, slot->length + length) != 0)
		return -1;
	last = slot->pieceCount > 0 ? &slot->piece[slot->pieceCount - 1] : NULL;
	if (last && last->type == type)
		last->length += length; /* seguido y del mismo tipo: el mismo trozo */
	else
	{
		if (slot->pieceCount >= ML_FQ_MAX_PIECES)
			return -1;
		slot->piece[slot->pieceCount].type = type;
		slot->piece[slot->pieceCount].offset = slot->length;
		slot->piece[slot->pieceCount].length = length;
		slot->pieceCount++;
	}
	memcpy(slot->data + slot->length, data, length);
	slot->length += length;
	return 0;
}

void ML_FqCommit(ML_FrameQueue *q)
{
	q->wr++;
}

ML_FqSlot *ML_FqPeek(ML_FrameQueue *q)
{
	return q->rd == q->wr ? NULL : &q->slot[q->rd % ML_FQ_SLOTS];
}

void ML_FqRelease(ML_FrameQueue *q)
{
	if (q->rd != q->wr)
		q->rd++;
}

unsigned long ML_FqCount(const ML_FrameQueue *q)
{
	return q->wr - q->rd;
}

void ML_FqNoteDrop(ML_FrameQueue *q)
{
	q->dropped++;
}

unsigned long ML_FqDropped(const ML_FrameQueue *q)
{
	return q->dropped;
}
