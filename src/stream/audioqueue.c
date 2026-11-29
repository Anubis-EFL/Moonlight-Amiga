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
 * audioqueue.c - cola de paquetes de audio (ver audioqueue.h).
 */
#include <string.h>

#include "platform.h"      /* ML_ALLOC / ML_FREE: AllocVec / FreeVec (0.1.142) */
#include "audioqueue.h"

int ML_AqInit(ML_AudioQueue *q)
{
	memset(q, 0, sizeof(*q));
	q->data = (unsigned char *)ML_ALLOC((size_t)ML_AQ_SLOTS * ML_AQ_SLOT_BYTES);
	return q->data != NULL ? 0 : -1;
}

void ML_AqFree(ML_AudioQueue *q)
{
	if (q->data != NULL)
		ML_FREE(q->data);
	memset(q, 0, sizeof(*q));
}

int ML_AqPush(ML_AudioQueue *q, const void *data, int length)
{
	int tookOld = 0;

	if (q->data == NULL || length <= 0 || length > ML_AQ_SLOT_BYTES) {
		q->oversize++;
		return -1;
	}
	if (q->wr - q->rd >= ML_AQ_SLOTS) {      /* llena: se tira el mas viejo */
		q->rd++;
		q->dropped++;
		tookOld = 1;
	}
	memcpy(q->data + (size_t)(q->wr % ML_AQ_SLOTS) * ML_AQ_SLOT_BYTES, data, (size_t)length);
	q->length[q->wr % ML_AQ_SLOTS] = (unsigned short)length;
	q->wr++;
	return tookOld;
}

int ML_AqPop(ML_AudioQueue *q, void *out)
{
	unsigned long i;
	int len;

	if (q->data == NULL || q->rd == q->wr)
		return 0;
	i = q->rd % ML_AQ_SLOTS;
	len = (int)q->length[i];
	memcpy(out, q->data + (size_t)i * ML_AQ_SLOT_BYTES, (size_t)len);
	q->rd++;
	return len;
}

unsigned long ML_AqCount(const ML_AudioQueue *q)
{
	return q->wr - q->rd;
}
