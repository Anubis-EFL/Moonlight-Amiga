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
 * ml_alloc.h - malloc, calloc, realloc y free del nucleo sobre exec.library
 * (AllocVec / FreeVec).
 *
 * Por que: el nucleo y ENet reservan y liberan memoria desde varios procesos
 * a la vez (AudioRecv reserva cada paquete de audio, AudioDec lo libera,
 * video, control...). La documentacion de vbcc (manual, 11.4) no dice que
 * malloc/free de vc.lib sean seguros entre procesos, y los gurus de las
 * pruebas con NOVIDEO son todos del gestor de memoria (AN_BadFreeAddr,
 * AN_FreeTwice, AN_MemCorrupt, paquete de audio con la secuencia corrupta).
 * AllocVec/FreeVec son la API de memoria del sistema, la misma para todas las
 * tareas (Libraries Manual, "Exec Memory"; los pools, en cambio, avisan de que
 * no protegen entre tareas, y aqui no se usan). El resto del programa ya
 * usa AllocVec (platform.h, plat_thread.c, framequeue.c).
 *
 * Los nombres son macros SIN parentesis: ENet los usa como punteros a funcion
 * ({ malloc, free, abort } en callbacks.c) y asi tambien le valen.
 *
 * Debe incluirse DESPUES de <stdlib.h> (Platform.h y enet/unix.h lo hacen). No
 * lo incluyas en un fichero que mezcle memoria de vc.lib: todo bloque que se
 * pide con malloc se devuelve con free dentro del mismo grupo de ficheros.
 */
#ifndef ML_ALLOC_H
#define ML_ALLOC_H

#include <stddef.h>

void *ML_Malloc(size_t size);
void *ML_Calloc(size_t count, size_t size);
void *ML_Realloc(void *ptr, size_t size);
void ML_Free(void *ptr);

/* free() de un bloque que ya no esta vivo: se cuentan y se ignoran (plat_mem.c). */
extern volatile unsigned long ML_MemBadFree;

#define malloc  ML_Malloc
#define calloc  ML_Calloc
#define realloc ML_Realloc
#define free    ML_Free

#endif /* ML_ALLOC_H */
